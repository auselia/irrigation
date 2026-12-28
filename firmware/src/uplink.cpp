// Wi-Fi uplink to the website, without the lab PC. See uplink.h.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
// in: ../include/site_config.h (SUPABASE_URL), ../include/secrets.h (the two keys)
#include "uplink.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <esp_crt_bundle.h>
#include <esp_heap_caps.h>
#include <esp_http_client.h>

#include <algorithm>
#include <deque>
#include <mutex>
#include <vector>

#include "app.h"
#include "civil_time.h"
#include "net.h"
#include "record_ring.h"
#include "sample_row.h"
#include "site_config.h"

namespace uplink {
namespace {

// The bridge-sync function takes up to 500 of each. Smaller batches keep each request short.
constexpr size_t kBatch = 100, kBatchBytes = 256 * 1024;
constexpr size_t kMaxResults = 20, kMaxInbox = 8;
constexpr uint32_t kEveryS = 60, kMaxWaitS = 300;
// One sample row is about 700 bytes, so 1 MB keeps about 24 h of samples.
constexpr size_t kSampleBytes = 1024 * 1024, kEventBytes = 256 * 1024;
// Used only if PSRAM is missing: about 1 h of samples.
constexpr size_t kSmallSampleBytes = 48 * 1024, kSmallEventBytes = 16 * 1024;

std::mutex mu;
rig::RecordRing* samples = nullptr;
rig::RecordRing* events = nullptr;
std::string last_status, last_applied;
std::vector<std::string> results;
std::deque<std::pair<std::string, std::string>> inbox;
int32_t last_config_seen = 0;

volatile uint64_t last_ok_ms = 0;
volatile int last_code = 0;

rig::RecordRing* makeRing(size_t big, size_t small) {
  auto* buf = static_cast<uint8_t*>(heap_caps_malloc(big, MALLOC_CAP_SPIRAM));
  size_t cap = big;
  if (!buf) {
    buf = static_cast<uint8_t*>(malloc(small));
    cap = buf ? small : 0;
  }
  return new rig::RecordRing(buf, cap);
}

void join(std::string& body, const char* name, const std::vector<std::string>& items) {
  body += "\"";
  body += name;
  body += "\":[";
  for (size_t i = 0; i < items.size(); i++) {
    if (i) body += ",";
    body += items[i];
  }
  body += "]";
}

// An event from before the clock was set (the boot event, often) gets the current time, as the
// bridge does. The website refuses times before 2026.
std::string withValidTime(const std::string& ev) {
  JsonDocument d;
  if (deserializeJson(d, ev) || rig::parseIso8601(d["ts"] | "") >= app::kValidAfter) return ev;
  d["ts"] = app::isoUtc(time(nullptr));
  std::string out;
  serializeJson(d, out);
  return out;
}

// One POST. Returns the HTTP status, or a negative number when there was no answer.
int post(const std::string& body, std::string& response) {
  static esp_http_client_handle_t client = nullptr;
  if (!client) {
    esp_http_client_config_t cfg = {};
    cfg.url = SUPABASE_URL "/functions/v1/bridge-sync";
    cfg.method = HTTP_METHOD_POST;
    cfg.timeout_ms = 15000;
    cfg.crt_bundle_attach = esp_crt_bundle_attach;
    client = esp_http_client_init(&cfg);
    if (!client) return -1;
    esp_http_client_set_header(client, "apikey", SUPABASE_PUBLISHABLE_KEY);
    esp_http_client_set_header(client, "x-bridge-key", UPLINK_KEY);
    esp_http_client_set_header(client, "Content-Type", "application/json");
  }
  if (esp_http_client_open(client, (int)body.size()) != ESP_OK) {
    esp_http_client_close(client);
    return -2;
  }
  size_t sent = 0;
  while (sent < body.size()) {
    int n = esp_http_client_write(client, body.data() + sent, (int)(body.size() - sent));
    if (n <= 0) break;
    sent += n;
  }
  int code = -3;
  if (sent == body.size() && esp_http_client_fetch_headers(client) >= 0) {
    code = esp_http_client_get_status_code(client);
    char buf[1024];
    int n;
    while ((n = esp_http_client_read(client, buf, sizeof buf)) > 0) response.append(buf, n);
  }
  esp_http_client_close(client);
  return code;
}

// One sync. Returns true when it worked. more is true while a backlog is left to send.
bool syncOnce(bool& more) {
  std::vector<std::string> ss, es, rs;
  uint64_t s_first = 0, e_first = 0;
  std::string body = "{";
  {
    std::lock_guard<std::mutex> lock(mu);
    ss = samples->peek(kBatch, kBatchBytes, s_first);
    es = events->peek(kBatch, kBatchBytes, e_first);
    rs = results;
    if (!last_status.empty()) body += "\"status\":" + last_status + ",";
    if (!last_applied.empty()) body += "\"applied\":" + last_applied + ",";
  }
  for (auto& e : es) e = withValidTime(e);
  join(body, "samples", ss);
  body += ",";
  join(body, "events", es);
  body += ",";
  join(body, "results", rs);
  body += "}";

  std::string response;
  int code = post(body, response);
  last_code = code;
  JsonDocument res;
  if (code != 200 || deserializeJson(res, response) || !(res["ok"] | false)) {
    Serial.printf("uplink: HTTP %d %.120s\n", code, response.c_str());
    return false;
  }

  std::lock_guard<std::mutex> lock(mu);
  samples->ack(s_first, ss.size());
  events->ack(e_first, es.size());
  results.erase(results.begin(), results.begin() + std::min(rs.size(), results.size()));
  // The website repeats the settings until the controller applies them. Hand each version to
  // the loop once, so a rejected version is not reported again every minute.
  JsonVariantConst cfg = res["config"];
  int32_t v = cfg["version"] | 0;
  if (v > 0 && v != last_config_seen && inbox.size() < kMaxInbox) {
    last_config_seen = v;
    std::string text;
    serializeJson(cfg, text);
    inbox.emplace_back("config/desired", text);
  }
  for (JsonVariantConst c : res["commands"].as<JsonArrayConst>()) {
    if (inbox.size() >= kMaxInbox) break;
    std::string text;
    serializeJson(c, text);
    inbox.emplace_back("cmd", text);
  }
  more = samples->count() > 0 || events->count() > 0;
  last_ok_ms = app::nowMs();
  return true;
}

void task(void*) {
  uint32_t wait_s = 20, fails = 0;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(wait_s * 1000));
    // No Wi-Fi or no clock yet: the website would refuse the times. Look again soon.
    if (!net::wifiUp() || time(nullptr) < app::kValidAfter) {
      wait_s = 10;
      continue;
    }
    bool more = false;
    if (syncOnce(more)) {
      fails = 0;
      wait_s = more ? 1 : kEveryS;
    } else {
      fails++;
      wait_s = std::min(kMaxWaitS, kEveryS << std::min<uint32_t>(fails - 1, 3));
    }
  }
}

}  // namespace

void begin() {
  samples = makeRing(kSampleBytes, kSmallSampleBytes);
  events = makeRing(kEventBytes, kSmallEventBytes);
  last_applied = "{\"version\":" + std::to_string(app::applied_version) + ",\"ok\":true}";
  last_config_seen = app::applied_version;
  // Core 0, away from the loop. The TLS handshake needs a large stack.
  xTaskCreatePinnedToCore(task, "uplink", 12288, nullptr, 1, nullptr, 0);
}

void telemetry(const std::string& msg) {
  JsonDocument in, row;
  if (deserializeJson(in, msg) || rig::parseIso8601(in["ts"] | "") < app::kValidAfter) return;
  rig::sampleRow(in.as<JsonVariantConst>(), row.to<JsonObject>());
  std::string text;
  serializeJson(row, text);
  std::lock_guard<std::mutex> lock(mu);
  samples->push(text);
}

void event(const std::string& msg) {
  std::lock_guard<std::mutex> lock(mu);
  events->push(msg);
}

void status(const std::string& msg) {
  std::lock_guard<std::mutex> lock(mu);
  last_status = msg;
}

void applied(const std::string& msg) {
  std::lock_guard<std::mutex> lock(mu);
  last_applied = msg;
}

void result(const std::string& msg) {
  std::lock_guard<std::mutex> lock(mu);
  if (results.size() < kMaxResults) results.push_back(msg);
}

void poll(const std::function<void(const std::string&, const std::string&)>& handler) {
  std::deque<std::pair<std::string, std::string>> batch;
  {
    std::lock_guard<std::mutex> lock(mu);
    batch.swap(inbox);
  }
  for (auto& m : batch) handler(m.first, m.second);
}

bool up() { return last_ok_ms != 0 && app::nowMs() - last_ok_ms < 180000; }

std::string report() {
  char line[160];
  std::lock_guard<std::mutex> lock(mu);
  snprintf(line, sizeof line, "uplink %s, last HTTP %d, %u s ago, waiting %u samples %u events, lost %llu",
           up() ? "ok" : "down", last_code, last_ok_ms ? (unsigned)((app::nowMs() - last_ok_ms) / 1000) : 0,
           (unsigned)samples->count(), (unsigned)events->count(),
           (unsigned long long)(samples->dropped() + events->dropped()));
  return line;
}

}  // namespace uplink
