// The MQTT messages of docs/CONTRACT.md: events, status and telemetry out, settings and commands in.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
#include "messages.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <esp_random.h>

#include "app.h"
#include "civil_time.h"
#include "modbus.h"
#include "net.h"
#include "relays.h"
#include "sensors.h"
#include "settings.h"
#include "uplink.h"

namespace messages {
namespace {

char boot_id[9];
uint32_t seq = 0;

void onSettings(const std::string& payload) {
  rig::Settings s;
  std::vector<std::string> errors;
  JsonDocument reply;
  if (rig::parseSettings(payload.data(), payload.size(), s, errors)) {
    // Settings come by two paths, MQTT and the Wi-Fi uplink. The broker can still hold an older
    // retained version after the uplink delivered a newer one. Never go back to it.
    if (s.version < app::applied_version) {
      Serial.printf("settings v%d ignored: v%d is newer\n", (int)s.version, (int)app::applied_version);
      return;
    }
    if (s.version != app::applied_version) {
      app::ctl.apply(s, app::nowMs());
      app::applied_version = s.version;
      app::prefs.putString("settings", payload.c_str());
      JsonDocument ev;
      ev["version"] = s.version;
      std::string data;
      serializeJson(ev, data);
      // New settings can stop a watering. Its end event goes out first.
      for (auto& e : app::ctl.takeEvents()) event(e.kind, e.target, e.data);
      event("config_applied", "", data);
    }
    reply["version"] = s.version;
    reply["ok"] = true;
  } else {
    // The controller keeps the last good settings.
    JsonDocument probe;
    deserializeJson(probe, payload);
    reply["version"] = probe["version"] | 0;
    reply["ok"] = false;
    JsonArray errs = reply["errors"].to<JsonArray>();
    for (const auto& e : errors) errs.add(e);
    std::string data;
    serializeJson(reply, data);
    event("config_rejected", "", data);
  }
  std::string out;
  serializeJson(reply, out);
  net::publish("config/applied", out, true);
  uplink::applied(out);
}

void onCommand(const std::string& payload) {
  JsonDocument d;
  JsonDocument res;
  if (deserializeJson(d, payload)) return;
  res["id"] = d["id"];
  std::string kind = d["kind"] | "", target = d["target"] | "", err;
  if (kind == "dose") {
    err = app::ctl.dose(target, d["ml"] | 0.0f, rig::parseIso8601(d["issued_at"] | ""), app::clockInfo());
  } else if (kind == "reset_alarm") {
    err = app::ctl.resetAlarm(target, d["code"] | "");
  } else {
    err = "unknown_command";
  }
  res["ok"] = err.empty();
  if (!err.empty()) res["error"] = err;
  std::string out;
  serializeJson(res, out);
  net::publish("cmd/result", out);
  uplink::result(out);
}

}  // namespace

void begin() { snprintf(boot_id, sizeof boot_id, "%08lx", (unsigned long)esp_random()); }

void event(const std::string& kind, const std::string& target, const std::string& data) {
  JsonDocument d;
  d["ts"] = app::isoUtc(time(nullptr));
  d["boot_id"] = boot_id;
  d["seq"] = ++seq;
  d["kind"] = kind;
  d["target"] = target;
  d["data"] = serialized(data);
  std::string out;
  serializeJson(d, out);
  net::publish("event", out);
  uplink::event(out);
  Serial.printf("event %s %s %s\n", kind.c_str(), target.c_str(), data.c_str());
}

void status() {
  static uint32_t hour_start_errors = 0;
  static uint64_t hour_start = 0;
  if (app::nowMs() - hour_start > 3600000) {
    hour_start = app::nowMs();
    hour_start_errors = modbus::errors();
  }
  JsonDocument d;
  d["online"] = true;
  d["ts"] = app::isoUtc(time(nullptr));
  d["fw"] = app::kFirmware;
  d["uptime_s"] = (uint32_t)(app::nowMs() / 1000);
  d["boot_id"] = boot_id;
  d["ntp_synced"] = net::ntpSyncedRecently();
  d["ip"] = net::ip();
  d["config_version"] = app::applied_version;
  d["free_heap"] = ESP.getFreeHeap();
  d["modbus_errors_1h"] = modbus::errors() - hour_start_errors;
  d["relays_ok"] = relays::ok();
  d["wifi_ip"] = net::wifiIp();
  d["wifi_rssi"] = net::wifiRssi();
  d["uplink_ok"] = uplink::up();
  std::string out;
  serializeJson(d, out);
  net::publish("status", out, true);
  uplink::status(out);
}

void telemetry(time_t ts) {
  JsonDocument d;
  d["ts"] = app::isoUtc(ts);
  sensors::addTelemetry(d);
  JsonObject r = d["relays"].to<JsonObject>();
  uint8_t st = relays::state();
  for (int p = 0; p < rig::kPlants; p++) r[rig::plantId(p)] = (bool)(st & (1 << (rig::plantRelay(p) - 1)));
  for (int t = 0; t < rig::kTimers; t++) r[rig::timerId(t)] = (bool)(st & (1 << (rig::timerRelay(t) - 1)));
  JsonArray lk = d["lockouts"].to<JsonArray>();
  for (const auto& id : app::ctl.lockouts()) lk.add(id);
  std::string out;
  serializeJson(d, out);
  net::publish("telemetry", out);
  uplink::telemetry(out);
}

void handle(const std::string& topic, const std::string& payload) {
  if (topic == "config/desired") onSettings(payload);
  else if (topic == "cmd") onCommand(payload);
}

}  // namespace messages
