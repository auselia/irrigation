#include "net.h"

#include <Arduino.h>
#include <ETH.h>
#include <SPI.h>
#include <esp_sntp.h>
#include <mqtt_client.h>

#include <deque>
#include <mutex>

#include "site_config.h"

namespace net {
namespace {
constexpr int kCs = 16, kIrq = 12, kRst = 39, kSck = 15, kMiso = 14, kMosi = 13;
constexpr size_t kMaxInbox = 16;

esp_mqtt_client_handle_t client = nullptr;
volatile bool eth_up = false, mqtt_up = false, reconnected = false;
volatile time_t last_ntp = 0;
std::mutex mu;
std::deque<std::pair<std::string, std::string>> inbox;
std::string partial_topic, partial_data;

std::string topic(const char* sub) { return std::string(MQTT_PREFIX) + sub; }

void onNet(arduino_event_id_t event) {
  switch (event) {
    case ARDUINO_EVENT_ETH_GOT_IP: eth_up = true; break;
    case ARDUINO_EVENT_ETH_DISCONNECTED:
    case ARDUINO_EVENT_ETH_LOST_IP:
    case ARDUINO_EVENT_ETH_STOP: eth_up = false; break;
    default: break;
  }
}

void onMqtt(void*, esp_event_base_t, int32_t id, void* data) {
  auto* e = static_cast<esp_mqtt_event_handle_t>(data);
  switch ((esp_mqtt_event_id_t)id) {
    case MQTT_EVENT_CONNECTED:
      mqtt_up = true;
      esp_mqtt_client_subscribe(client, topic("config/desired").c_str(), 1);
      esp_mqtt_client_subscribe(client, topic("cmd").c_str(), 1);
      reconnected = true;
      break;
    case MQTT_EVENT_DISCONNECTED: mqtt_up = false; break;
    case MQTT_EVENT_DATA: {
      // Large payloads arrive in pieces; the first piece carries the topic.
      if (e->current_data_offset == 0) {
        partial_topic.assign(e->topic, e->topic_len);
        partial_data.clear();
      }
      partial_data.append(e->data, e->data_len);
      if (e->current_data_offset + e->data_len < e->total_data_len) break;
      const std::string prefix = MQTT_PREFIX;
      if (partial_topic.rfind(prefix, 0) != 0) break;
      std::lock_guard<std::mutex> lock(mu);
      if (inbox.size() < kMaxInbox) inbox.emplace_back(partial_topic.substr(prefix.size()), partial_data);
      break;
    }
    default: break;
  }
}

void onNtp(struct timeval*) { last_ntp = time(nullptr); }
}  // namespace

void begin() {
  Network.onEvent(onNet);
  ETH.begin(ETH_PHY_W5500, 1, kCs, kIrq, kRst, SPI2_HOST, kSck, kMiso, kMosi);
#ifdef STATIC_IP
  ETH.config(IPAddress(STATIC_IP), IPAddress(STATIC_GATEWAY), IPAddress(STATIC_SUBNET), IPAddress(STATIC_DNS));
#endif

  setenv("TZ", LOCAL_TZ, 1);
  tzset();
  esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
  esp_sntp_setservername(0, NTP_SERVER_1);
  esp_sntp_setservername(1, NTP_SERVER_2);
  sntp_set_time_sync_notification_cb(onNtp);
  esp_sntp_init();

  static const std::string will_topic = topic("status");
  esp_mqtt_client_config_t cfg = {};
  cfg.broker.address.uri = MQTT_URI;
  cfg.credentials.username = MQTT_USER;
  cfg.credentials.client_id = "auselia-controller";
  cfg.credentials.authentication.password = MQTT_PASSWORD;
  cfg.session.keepalive = 30;
  cfg.session.last_will.topic = will_topic.c_str();
  cfg.session.last_will.msg = "{\"online\":false}";
  cfg.session.last_will.qos = 1;
  cfg.session.last_will.retain = 1;
  cfg.buffer.size = 8192;
  cfg.network.reconnect_timeout_ms = 5000;
  // Keep at most ~3 h of telemetry plus events while the broker is unreachable.
  cfg.outbox.limit = 256 * 1024;
  client = esp_mqtt_client_init(&cfg);
  esp_mqtt_client_register_event(client, MQTT_EVENT_ANY, onMqtt, nullptr);
  esp_mqtt_client_start(client);
}

bool ethUp() { return eth_up; }
bool mqttUp() { return mqtt_up; }
std::string ip() { return eth_up ? std::string(ETH.localIP().toString().c_str()) : std::string(); }
bool ntpSyncedRecently() { return last_ntp != 0 && time(nullptr) - last_ntp < 24 * 3600; }

bool publish(const char* sub, const std::string& payload, bool retain) {
  if (!client) return false;
  int id = esp_mqtt_client_enqueue(client, topic(sub).c_str(), payload.data(), (int)payload.size(), 1, retain, true);
  return id >= 0;
}

void poll(const std::function<void(const std::string&, const std::string&)>& handler) {
  std::deque<std::pair<std::string, std::string>> batch;
  {
    std::lock_guard<std::mutex> lock(mu);
    batch.swap(inbox);
  }
  for (auto& m : batch) handler(m.first, m.second);
}

bool takeReconnected() {
  bool r = reconnected;
  reconnected = false;
  return r;
}
}  // namespace net
