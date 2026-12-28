// The serial console for bench work: scale readings, calibration and a pump test.
// Author: Nicolás Villegas Castillo - Universidad de los Andes, after Matthias Ruhe's Motores.cpp
#include "console.h"

#include <Arduino.h>

#include <string>

#include "app.h"
#include "messages.h"
#include "net.h"
#include "relays.h"
#include "sensors.h"
#include "uplink.h"

namespace console {
namespace {

// The pump test lets a person find which relay drives which pump, or measure a pump's flow into
// a container. It ignores the watering lockouts on purpose (for example a broken jug scale). It never
// runs during a watering and never longer than kMaxTestS.
constexpr float kKeyTestS = 30, kMaxTestS = 60;
int test_channel = 0;
uint64_t test_until = 0;
bool watching = false;

const char* kHelp =
    "commands: 1-8 run that pump 30 s, 0 stops | raw | watch | pump <ch> [s] | nettest | "
    "cal <id> zero | cal <id> span <grams> | cal <id> clear";

void startPumpTest(int ch, float secs) {
  if (ch < 1 || ch > 8 || secs <= 0 || secs > kMaxTestS) {
    Serial.println("usage: pump <channel 1-8> [seconds, up to 60, default 30]");
  } else if (app::ctl.busy() || app::ctl.relay() != 0) {
    Serial.println("refused: a watering is running");
  } else if (!relays::ok()) {
    Serial.println("refused: relay driver not answering");
  } else {
    test_channel = ch;
    test_until = app::nowMs() + (uint64_t)(secs * 1000);
    Serial.printf("pump test CH%d on for %.1f s (0 or Enter stops)\n", ch, secs);
    messages::event("pump_test", "", "{\"channel\":" + std::to_string(ch) + ",\"seconds\":" + std::to_string(secs) + "}");
  }
}

void run(const std::string& line) {
  int ch = 0;
  float secs = kKeyTestS;
  if (sscanf(line.c_str(), "pump %d %f", &ch, &secs) >= 1) {
    startPumpTest(ch, secs);
    return;
  }
  char target[8] = {}, what[8] = {};
  float grams = 0;
  int n = sscanf(line.c_str(), "cal %7s %7s %f", target, what, &grams);
  if (line == "raw" || line == "status") {
    sensors::printScales();
    Serial.printf("eth %d mqtt %d ip %s ntp %d relays 0x%02x ok %d settings v%d\n", net::ethUp(), net::mqttUp(),
                  net::ip().c_str(), net::ntpSyncedRecently(), relays::state(), relays::ok(), (int)app::applied_version);
    Serial.printf("wifi %d ip %s rssi %d dBm\n", net::wifiUp(), net::wifiIp().c_str(), net::wifiRssi());
    Serial.println(uplink::report().c_str());
  } else if (line == "watch") {
    watching = !watching;
    Serial.println(watching ? "watching the scales every second; press Enter to stop" : "stopped");
  } else if (line == "nettest") {
    Serial.printf("internet check over Wi-Fi: %d (204 = OK, 200/30x = captive portal, <0 = no connection)\n",
                  net::internetCheck());
  } else if (n >= 2) {
    Serial.println(sensors::calibrate(target, what, grams, n == 3).c_str());
  } else {
    Serial.println(kHelp);
  }
}

}  // namespace

void stopPumpTest(const char* why) {
  if (!test_channel) return;
  Serial.printf("pump test CH%d off (%s)\n", test_channel, why);
  test_channel = 0;
}

int pumpTest(uint64_t now) {
  if (test_channel && (now >= test_until || app::ctl.relay() != 0)) stopPumpTest(now >= test_until ? "time" : "watering started");
  return test_channel;
}

void poll(uint64_t now) {
  static std::string line;
  while (Serial.available()) {
    char ch = (char)Serial.read();
    // Single keys with no Enter, as in Matthias's relay test: 1-8 runs that pump, 0 stops it.
    if (line.empty() && ch >= '0' && ch <= '8') {
      if (ch == '0') stopPumpTest("0 pressed");
      else startPumpTest(ch - '0', kKeyTestS);
      continue;
    }
    if (ch != '\n' && ch != '\r') {
      if (line.size() < 80) line += ch;
      continue;
    }
    if (line.empty()) {  // Enter alone stops the watch and the pump test
      if (watching) {
        watching = false;
        Serial.println("stopped");
      }
      stopPumpTest("Enter");
      continue;
    }
    run(line);
    line.clear();
  }
  static uint64_t last_watch = 0;
  if (watching && now - last_watch >= 1000) {
    last_watch = now;
    Serial.printf("--- %s\n", app::isoUtc(time(nullptr)).c_str() + 11);
    sensors::printScales();
  }
}

}  // namespace console
