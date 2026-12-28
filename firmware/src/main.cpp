// The controller's start-up and main loop. The loop runs the watering logic, drives the relays and talks MQTT.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
// in:  ../include/site_config.h, ../include/secrets.h
#include <Arduino.h>
#include <Wire.h>
#include <esp_task_wdt.h>

#include "app.h"
#include "board.h"
#include "console.h"
#include "messages.h"
#include "net.h"
#include "relays.h"
#include "rtc.h"
#include "sensors.h"
#include "site_config.h"
#include "uplink.h"

using app::ctl;
using app::nowMs;

void setup() {
  // Relays first. The expander keeps its outputs through an ESP32 reset, so a pump that was on stays on until this.
  Wire.begin(board::kI2cSda, board::kI2cScl, board::kI2cHz);
  bool relays_ok = relays::begin();

  Serial.begin(115200);
  delay(200);
  Serial.printf("\nAuselia controller %s, relays %s\n", app::kFirmware, relays_ok ? "off" : "NOT ANSWERING");

  static const int relay_map[rig::kPlants + rig::kTimers] = {RELAY_P1, RELAY_P2, RELAY_P3, RELAY_P4, RELAY_P5, RELAY_EM, RELAY_L40};
  if (!rig::setRelayMap(relay_map)) Serial.println("relay channels in site_config.h are not one-to-one: using the default plan");
  for (int p = 0; p < rig::kPlants; p++) Serial.printf("%s pump on relay CH%d\n", rig::plantId(p), rig::plantRelay(p));

  messages::begin();
  app::prefs.begin("rig", false);

  // The RTC gives the time until NTP answers.
  time_t t;
  if (rtc::read(t) && t >= app::kValidAfter) {
    struct timeval tv = {t, 0};
    settimeofday(&tv, nullptr);
  }

  // The last settings and state come from flash, so the plants get water without the network.
  String saved = app::prefs.getString("settings", "");
  if (saved.length()) {
    rig::Settings s;
    std::vector<std::string> errors;
    if (rig::parseSettings(saved.c_str(), saved.length(), s, errors)) {
      ctl.apply(s, nowMs());
      app::applied_version = s.version;
    }
  }
  ctl.loadState(app::prefs.getString("state", "").c_str());
  ctl.hardwareFault(!relays_ok, nowMs());

  net::begin();
  uplink::begin();
  sensors::begin();
  sensors::printCalibration();

  esp_task_wdt_config_t wdt = {.timeout_ms = 15000, .idle_core_mask = 0, .trigger_panic = true};
  esp_task_wdt_reconfigure(&wdt);
  esp_task_wdt_add(nullptr);
  messages::event("boot", "", std::string("{\"fw\":\"") + app::kFirmware + "\",\"reset_reason\":" + std::to_string((int)esp_reset_reason()) + "}");
}

void loop() {
  esp_task_wdt_reset();
  uint64_t now = nowMs();
  rig::ClockInfo clk = app::clockInfo();

  rig::Reading plants[rig::kPlants];
  rig::Reading jug;
  sensors::readings(plants, jug);
  ctl.tick(now, clk, plants, jug);

  // Switch the one channel that the controller (or a pump test) wants. Read the expander back every second.
  static uint64_t last_verify = 0;
  int test = console::pumpTest(now);
  bool hw_ok = relays::set(test ? test : ctl.relay());
  if (now - last_verify >= 1000) {
    last_verify = now;
    hw_ok = relays::verify() && hw_ok;
  }
  ctl.hardwareFault(!hw_ok, now);
  if (!hw_ok) {
    console::stopPumpTest("relay fault");
    relays::set(0);
  }

  bool save = false;
  for (auto& e : ctl.takeEvents()) {
    messages::event(e.kind, e.target, e.data);
    save = true;
  }
  net::poll(messages::handle);
  uplink::poll(messages::handle);

  // Telemetry once a minute, on the minute when the clock is set.
  static int64_t last_minute = -1;
  static uint64_t last_tele = 0;
  time_t ts = time(nullptr);
  if (clk.known ? (ts / 60 != last_minute) : (now - last_tele >= 60000)) {
    last_minute = ts / 60;
    last_tele = now;
    messages::telemetry(clk.known ? (ts / 60) * 60 : ts);
  }

  static uint64_t last_status = 0;
  if (net::takeReconnected() || now - last_status >= 30000) {
    last_status = now;
    messages::status();
  }

  // Keep the RTC in step with NTP, once an hour.
  static uint64_t last_rtc = 0;
  if (net::ntpSyncedRecently() && (last_rtc == 0 || now - last_rtc >= 3600000)) {
    last_rtc = now;
    rtc::write(time(nullptr));
  }

  static uint64_t last_save = 0;
  if (save || now - last_save >= 300000) {
    last_save = now;
    app::prefs.putString("state", ctl.saveState().c_str());
  }

  console::poll(now);
  delay(100);
}
