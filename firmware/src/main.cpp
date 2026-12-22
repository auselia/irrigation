// Auselia irrigation controller. See docs/CONTRACT.md (messages), docs/hardware.md (pins),
// lib/rig/Controller.h (watering and safety rules).
//
// Two tasks:
//   sensors  reads the analog scales every second and the RS485 probes every 10 s
//   loop     runs the controller 10 times a second, drives the relays, talks MQTT
// The controller keeps watering with its last settings (stored in flash) when the network,
// the broker or the lab PC is down.
#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <Wire.h>
#include <esp_random.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>

#include <cmath>
#include <mutex>
#include "board.h"

#include "civil_time.h"
#include "controller.h"
#include "scale.h"
#include "settings.h"
#include "modbus.h"
#include "net.h"
#include "relays.h"
#include "rtc.h"
#include "site_config.h"

static const char* kFirmware = "0.1.0";
static constexpr time_t kValidAfter = 1767225600;  // 2026-01-01: anything earlier means no clock yet

struct ScaleCfg {
  int pin;
  const char* target;
  float zero_mv;   // grams = (mV - zero_mv) * g_per_mv
  float g_per_mv;
};
// Converts Matthias's calibration (kg = (V - V0) / slope) to the firmware's form.
static constexpr ScaleCfg scale(int pin, const char* target, double v0_volts, double slope_v_per_kg) {
  return {pin, target, float(v0_volts) * 1000.0f, 1.0f / float(slope_v_per_kg)};
}
static const ScaleCfg kScales[] = {
#ifdef SCALE1_GPIO
    scale(SCALE1_GPIO, SCALE1_TARGET, SCALE1_V0, SCALE1_SLOPE),
#endif
#ifdef SCALE2_GPIO
    scale(SCALE2_GPIO, SCALE2_TARGET, SCALE2_V0, SCALE2_SLOPE),
#endif
#ifdef SCALE3_GPIO
    scale(SCALE3_GPIO, SCALE3_TARGET, SCALE3_V0, SCALE3_SLOPE),
#endif
#ifdef SCALE4_GPIO
    scale(SCALE4_GPIO, SCALE4_TARGET, SCALE4_V0, SCALE4_SLOPE),
#endif
};

struct SoilCfg {
  uint8_t addr;
  const char* plant;
};
static const SoilCfg kSoil[] = {
#ifdef SOIL1_ADDRESS
    {SOIL1_ADDRESS, SOIL1_PLANT},
#endif
#ifdef SOIL2_ADDRESS
    {SOIL2_ADDRESS, SOIL2_PLANT},
#endif
#ifdef SOIL3_ADDRESS
    {SOIL3_ADDRESS, SOIL3_PLANT},
#endif
};
static constexpr int kNumScales = sizeof(kScales) / sizeof(kScales[0]);
static constexpr int kNumSoil = sizeof(kSoil) / sizeof(kSoil[0]);

// ---------------- shared sensor state ----------------
struct ScaleState {
  rig::ScaleFilter filter{float(SCALE_STABLE_BAND_G)};
  bool ok = false;
  float last_mv = 0;
};
struct SoilState {
  bool ok = false;
  float moisture = NAN, t = NAN, ec = NAN;
};
struct AirState {
  bool ok = false;
  float t = NAN, rh = NAN;
};
static std::mutex sens_mu;
static ScaleState scales[kNumScales];
static SoilState soil[kNumSoil];
static AirState air;

static rig::Controller ctl;
static Preferences prefs;
static char boot_id[9];
static uint32_t seq = 0;
static int32_t applied_version = 0;
// Calibration set from the serial console (overrides site_config.h, overridden by settings).
static float cal_zero[kNumScales], cal_gpm[kNumScales];

static uint64_t nowMs() { return (uint64_t)(esp_timer_get_time() / 1000); }

static std::string isoUtc(time_t t) {
  char buf[24];
  struct tm tm;
  gmtime_r(&t, &tm);
  strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &tm);
  return buf;
}


static rig::ClockInfo clockInfo() {
  rig::ClockInfo c;
  time_t t = time(nullptr);
  if (t < kValidAfter) return c;
  struct tm lt;
  localtime_r(&t, &lt);
  c.known = true;
  c.utc_s = t;
  c.day = lt.tm_year * 1000 + lt.tm_yday;
  c.minute = lt.tm_hour * 60 + lt.tm_min;
  return c;
}

// Calibration for scale i, in order of precedence: settings, serial console, site_config.h.
static void calFor(int i, float& zero, float& gpm) {
  zero = cal_zero[i];
  gpm = cal_gpm[i];
  int p = rig::plantIndex(kScales[i].target);
  if (p >= 0) {
    const rig::ScaleCal& sc = ctl.settings().plants[p].scale;
    if (sc.set) {
      zero = sc.zero_raw;
      gpm = sc.g_per_count;
    }
  }
}

// ---------------- publishing ----------------

static void publishEvent(const std::string& kind, const std::string& target, const std::string& data) {
  JsonDocument d;
  d["ts"] = isoUtc(time(nullptr));
  d["boot_id"] = boot_id;
  d["seq"] = ++seq;
  d["kind"] = kind;
  d["target"] = target;
  d["data"] = serialized(data);
  std::string out;
  serializeJson(d, out);
  net::publish("event", out);
  Serial.printf("event %s %s %s\n", kind.c_str(), target.c_str(), data.c_str());
}

static void publishStatus() {
  static uint32_t hour_start_errors = 0;
  static uint64_t hour_start = 0;
  if (nowMs() - hour_start > 3600000) {
    hour_start = nowMs();
    hour_start_errors = modbus::errors();
  }
  JsonDocument d;
  d["online"] = true;
  d["ts"] = isoUtc(time(nullptr));
  d["fw"] = kFirmware;
  d["uptime_s"] = (uint32_t)(nowMs() / 1000);
  d["boot_id"] = boot_id;
  d["ntp_synced"] = net::ntpSyncedRecently();
  d["ip"] = net::ip();
  d["config_version"] = applied_version;
  d["free_heap"] = ESP.getFreeHeap();
  d["modbus_errors_1h"] = modbus::errors() - hour_start_errors;
  d["relays_ok"] = relays::ok();
  d["wifi_ip"] = net::wifiIp();
  d["wifi_rssi"] = net::wifiRssi();
  std::string out;
  serializeJson(d, out);
  net::publish("status", out, true);
}

static void publishTelemetry(time_t ts) {
  JsonDocument d;
  d["ts"] = isoUtc(ts);
  std::lock_guard<std::mutex> lock(sens_mu);
  JsonObject sc = d["scales"].to<JsonObject>();
  for (int i = 0; i < kNumScales; i++) {
    JsonObject o = sc[kScales[i].target].to<JsonObject>();
    float zero, gpm;
    calFor(i, zero, gpm);
    bool ok = scales[i].ok && scales[i].filter.ready();
    o["ok"] = ok;
    if (ok) {
      float raw = scales[i].filter.raw();
      o["raw"] = std::round(raw * 100) / 100;
      o["weight_g"] = std::round(rig::toGrams(raw, zero, gpm) * 10) / 10;
      o["stable"] = scales[i].filter.stable(gpm);
    }
  }
  JsonObject so = d["soil"].to<JsonObject>();
  for (int i = 0; i < kNumSoil; i++) {
    JsonObject o = so[kSoil[i].plant].to<JsonObject>();
    o["ok"] = soil[i].ok;
    if (soil[i].ok) {
      o["moisture_pct"] = soil[i].moisture;
      o["t_c"] = soil[i].t;
      o["ec_us_cm"] = soil[i].ec;
    }
  }
  JsonObject a = d["air"].to<JsonObject>();
  a["ok"] = air.ok;
  if (air.ok) {
    a["t_c"] = air.t;
    a["rh_pct"] = air.rh;
  }
  JsonObject r = d["relays"].to<JsonObject>();
  uint8_t st = relays::state();
  for (int p = 0; p < rig::kPlants; p++) r[rig::plantId(p)] = (bool)(st & (1 << (rig::plantRelay(p) - 1)));
  for (int t = 0; t < rig::kTimers; t++) r[rig::timerId(t)] = (bool)(st & (1 << (rig::timerRelay(t) - 1)));
  JsonArray lk = d["lockouts"].to<JsonArray>();
  for (const auto& id : ctl.lockouts()) lk.add(id);
  std::string out;
  serializeJson(d, out);
  net::publish("telemetry", out);
}

// ---------------- settings and commands from the bridge ----------------

static void onSettings(const std::string& payload) {
  rig::Settings s;
  std::vector<std::string> errors;
  JsonDocument reply;
  if (rig::parseSettings(payload.data(), payload.size(), s, errors)) {
    if (s.version != applied_version) {
      ctl.apply(s, nowMs());
      applied_version = s.version;
      prefs.putString("settings", payload.c_str());
      JsonDocument ev;
      ev["version"] = s.version;
      std::string data;
      serializeJson(ev, data);
      for (auto& e : ctl.takeEvents()) publishEvent(e.kind, e.target, e.data);  // e.g. an aborted watering
      publishEvent("config_applied", "", data);
    }
    reply["version"] = s.version;
    reply["ok"] = true;
  } else {
    // Keep running the last good settings.
    JsonDocument probe;
    deserializeJson(probe, payload);
    reply["version"] = probe["version"] | 0;
    reply["ok"] = false;
    JsonArray errs = reply["errors"].to<JsonArray>();
    for (const auto& e : errors) errs.add(e);
    std::string data;
    serializeJson(reply, data);
    publishEvent("config_rejected", "", data);
  }
  std::string out;
  serializeJson(reply, out);
  net::publish("config/applied", out, true);
}

static void onCommand(const std::string& payload) {
  JsonDocument d;
  JsonDocument res;
  if (deserializeJson(d, payload)) return;
  res["id"] = d["id"];
  std::string kind = d["kind"] | "", target = d["target"] | "", err;
  if (kind == "dose") {
    err = ctl.dose(target, d["ml"] | 0.0f, rig::parseIso8601(d["issued_at"] | ""), clockInfo());
  } else if (kind == "reset_alarm") {
    err = ctl.resetAlarm(target, d["code"] | "");
  } else {
    err = "unknown_command";
  }
  res["ok"] = err.empty();
  if (!err.empty()) res["error"] = err;
  std::string out;
  serializeJson(res, out);
  net::publish("cmd/result", out);
}

// ---------------- sensor task ----------------

static void sensorTask(void*) {
  uint64_t last_bus = 0;
  for (;;) {
    for (int i = 0; i < kNumScales; i++) {
      // The ESP32 ADC is noisy (about 20 mV per sample here): average many samples per reading.
      // Average over SCALE_AVERAGE_MS, a whole number of mains cycles, so hum cancels.
      uint32_t sum = 0, n = 0;
      uint64_t start = esp_timer_get_time();
      while (esp_timer_get_time() - start < SCALE_AVERAGE_MS * 1000) {
        sum += analogReadMilliVolts(kScales[i].pin);
        n++;
        delayMicroseconds(50);
      }
      float mv = n ? sum / (float)n : 0;
      std::lock_guard<std::mutex> lock(sens_mu);
      // Near 0 V or the rail: the amplifier is unplugged or saturated.
      scales[i].ok = mv > 20 && mv < 3100;
      scales[i].last_mv = mv;
      if (scales[i].ok) scales[i].filter.push(mv, nowMs());
      else scales[i].filter.reset();
    }
    if (nowMs() - last_bus >= 10000) {
      last_bus = nowMs();
      uint16_t r[3];
      AirState a;
      if (modbus::read(AIR_ADDRESS, 4, 0x0001, 2, r)) a = {true, (int16_t)r[0] / 10.0f, r[1] / 10.0f};
      SoilState so[kNumSoil];
      for (int i = 0; i < kNumSoil; i++)
        if (modbus::read(kSoil[i].addr, 3, 0x0000, 3, r)) so[i] = {true, r[0] / 10.0f, (int16_t)r[1] / 10.0f, (float)r[2]};
      std::lock_guard<std::mutex> lock(sens_mu);
      air = a;
      for (int i = 0; i < kNumSoil; i++) soil[i] = so[i];
    }
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

// ---------------- serial console (bench calibration) ----------------

static bool watching = false;

// Bench test: switch one relay on to see which pump it drives (or to measure its flow into a
// container). Bypasses the watering logic's lockouts on purpose (e.g. a broken jug scale), but
// never runs during a watering, never longer than 60 s, and 0 or Enter stops it.
static constexpr float kKeyTestS = 30, kMaxTestS = 60;
static int test_channel = 0;
static uint64_t test_until = 0;
static void stopPumpTest(const char* why) {
  if (!test_channel) return;
  Serial.printf("pump test CH%d off (%s)\n", test_channel, why);
  test_channel = 0;
}

// One line per scale: filtered and latest raw millivolts, grams, stable or not.
static void printScales() {
  std::lock_guard<std::mutex> lock(sens_mu);
  for (int i = 0; i < kNumScales; i++) {
    float zero, gpm;
    calFor(i, zero, gpm);
    float raw = scales[i].filter.raw();
    Serial.printf("%s: %.2f mV (now %.1f) -> %.1f g %s | zero %.2f, %.4f g/mV\n", kScales[i].target, raw,
                  scales[i].last_mv, rig::toGrams(raw, zero, gpm), scales[i].filter.stable(gpm) ? "stable" : "unstable",
                  zero, gpm);
  }
}

static void console() {
  static std::string line;
  while (Serial.available()) {
    char ch = (char)Serial.read();
    // Single keys, no Enter (like Matthias's relay test): 1-8 runs that pump 30 s, 0 stops.
    if (line.empty() && ch >= '0' && ch <= '8') {
      if (ch == '0') {
        stopPumpTest("0 pressed");
      } else {
        char cmd[16];
        snprintf(cmd, sizeof cmd, "pump %c %d", ch, (int)kKeyTestS);
        line = cmd;
        ch = '\n';
      }
      if (ch != '\n') continue;
    }
    if (ch != '\n' && ch != '\r') {
      if (line.size() < 80) line += ch;
      continue;
    }
    if (line.empty()) {
      if (watching) {
        watching = false;
        Serial.println("stopped");
      }
      stopPumpTest("Enter");
      continue;
    }
    int pch = 0;
    float secs = kKeyTestS;
    if (sscanf(line.c_str(), "pump %d %f", &pch, &secs) >= 1) {
      if (pch < 1 || pch > 8 || secs <= 0 || secs > kMaxTestS) {
        Serial.println("usage: pump <channel 1-8> [seconds, up to 60, default 30]");
      } else if (ctl.busy() || ctl.relay() != 0) {
        Serial.println("refused: a watering is running");
      } else if (!relays::ok()) {
        Serial.println("refused: relay driver not answering");
      } else {
        test_channel = pch;
        test_until = nowMs() + (uint64_t)(secs * 1000);
        Serial.printf("pump test CH%d on for %.1f s (0 or Enter stops)\n", pch, secs);
        publishEvent("pump_test", "", "{\"channel\":" + std::to_string(pch) + ",\"seconds\":" + std::to_string(secs) + "}");
      }
      line.clear();
      continue;
    }
    char target[8] = {}, what[8] = {};
    float grams = 0;
    int n = sscanf(line.c_str(), "cal %7s %7s %f", target, what, &grams);
    if (line == "raw" || line == "status") {
      printScales();
      Serial.printf("eth %d mqtt %d ip %s ntp %d relays 0x%02x ok %d settings v%d\n", net::ethUp(), net::mqttUp(),
                    net::ip().c_str(), net::ntpSyncedRecently(), relays::state(), relays::ok(), (int)applied_version);
      Serial.printf("wifi %d ip %s rssi %d dBm\n", net::wifiUp(), net::wifiIp().c_str(), net::wifiRssi());
    } else if (line == "watch") {
      watching = !watching;
      Serial.println(watching ? "watching the scales every second; press Enter to stop" : "stopped");
    } else if (line == "nettest") {
      Serial.printf("internet check over Wi-Fi: %d (204 = OK, 200/30x = captive portal, <0 = no connection)\n",
                    net::internetCheck());
    } else if (n >= 2) {
      int i = -1;
      for (int k = 0; k < kNumScales; k++) if (strcmp(kScales[k].target, target) == 0) i = k;
      float raw;
      {
        std::lock_guard<std::mutex> lock(sens_mu);
        raw = i >= 0 ? scales[i].filter.raw() : 0;
      }
      bool changed = false;
      if (i < 0) {
        Serial.println("unknown scale");
      } else if (strcmp(what, "zero") == 0) {
        cal_zero[i] = raw;
        changed = true;
        Serial.printf("%s zero = %.2f mV (saved)\n", target, raw);
      } else if (strcmp(what, "span") == 0 && n == 3 && grams > 0 && std::fabs(raw - cal_zero[i]) > 1) {
        cal_gpm[i] = grams / (raw - cal_zero[i]);
        changed = true;
        Serial.printf("%s %.4f g/mV (saved)\n", target, cal_gpm[i]);
      } else if (strcmp(what, "clear") == 0) {
        cal_zero[i] = kScales[i].zero_mv;
        cal_gpm[i] = kScales[i].g_per_mv;
        changed = true;
        Serial.printf("%s back to site_config.h\n", target);
      } else {
        Serial.println("usage: cal <p1|p2|..> zero | cal <id> span <grams on the scale> | cal <id> clear");
      }
      if (changed) {
        char key[12];
        snprintf(key, sizeof key, "cal_%s", target);
        float pair[2] = {cal_zero[i], cal_gpm[i]};
        prefs.putBytes(key, pair, sizeof pair);
      }
    } else {
      Serial.println("commands: 1-8 run that pump 30 s, 0 stops | raw | watch | pump <ch> [s] | nettest | cal <id> zero | cal <id> span <grams> | cal <id> clear");
    }
    line.clear();
  }
}

// ---------------- setup / loop ----------------

void setup() {
  // Relays first: the expander keeps its outputs through an ESP32 reset.
  Wire.begin(board::kI2cSda, board::kI2cScl, board::kI2cHz);
  bool relays_ok = relays::begin();

  Serial.begin(115200);
  delay(200);
  Serial.printf("\nAuselia controller %s, relays %s\n", kFirmware, relays_ok ? "off" : "NOT ANSWERING");

  static const int relay_map[rig::kPlants + rig::kTimers] = {RELAY_P1, RELAY_P2, RELAY_P3, RELAY_P4, RELAY_P5, RELAY_EM, RELAY_L40};
  if (!rig::setRelayMap(relay_map)) Serial.println("relay channels in site_config.h are not one-to-one: using the default plan");

  snprintf(boot_id, sizeof boot_id, "%08lx", (unsigned long)esp_random());
  prefs.begin("rig", false);

  for (int i = 0; i < kNumScales; i++) {
    cal_zero[i] = kScales[i].zero_mv;
    cal_gpm[i] = kScales[i].g_per_mv;
    char key[12];
    snprintf(key, sizeof key, "cal_%s", kScales[i].target);
    float pair[2];
    if (prefs.getBytes(key, pair, sizeof pair) == sizeof pair) {
      cal_zero[i] = pair[0];
      cal_gpm[i] = pair[1];
    }
  }

  for (int i = 0; i < kNumScales; i++)
    Serial.printf("scale GPIO%d = %s: zero %.1f mV, %.3f g/mV\n", kScales[i].pin, kScales[i].target, cal_zero[i], cal_gpm[i]);
  for (int p = 0; p < rig::kPlants; p++) Serial.printf("%s pump on relay CH%d\n", rig::plantId(p), rig::plantRelay(p));

  // Time from the RTC until NTP answers.
  time_t t;
  if (rtc::read(t) && t >= kValidAfter) {
    struct timeval tv = {t, 0};
    settimeofday(&tv, nullptr);
  }

  // Last settings and state from flash: the plants keep being watered without the network.
  String saved = prefs.getString("settings", "");
  if (saved.length()) {
    rig::Settings s;
    std::vector<std::string> errors;
    if (rig::parseSettings(saved.c_str(), saved.length(), s, errors)) {
      ctl.apply(s, nowMs());
      applied_version = s.version;
    }
  }
  ctl.loadState(prefs.getString("state", "").c_str());
  ctl.hardwareFault(!relays_ok, nowMs());

  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);
  modbus::begin(9600);
  net::begin();
  xTaskCreatePinnedToCore(sensorTask, "sensors", 8192, nullptr, 2, nullptr, 0);

  esp_task_wdt_config_t wdt = {.timeout_ms = 15000, .idle_core_mask = 0, .trigger_panic = true};
  esp_task_wdt_reconfigure(&wdt);
  esp_task_wdt_add(nullptr);
  publishEvent("boot", "", std::string("{\"fw\":\"") + kFirmware + "\",\"reset_reason\":" + std::to_string((int)esp_reset_reason()) + "}");
}

void loop() {
  esp_task_wdt_reset();
  uint64_t now = nowMs();
  rig::ClockInfo clk = clockInfo();

  rig::Reading plants[rig::kPlants];
  rig::Reading jug;
  {
    std::lock_guard<std::mutex> lock(sens_mu);
    for (int i = 0; i < kNumScales; i++) {
      float zero, gpm;
      calFor(i, zero, gpm);
      rig::Reading r;
      r.valid = scales[i].ok && scales[i].filter.ready();
      r.grams = rig::toGrams(scales[i].filter.raw(), zero, gpm);
      r.stable = scales[i].filter.stable(gpm);
      r.at_ms = scales[i].filter.at_ms();
      int p = rig::plantIndex(kScales[i].target);
      if (p >= 0) plants[p] = r;
      else if (strcmp(kScales[i].target, "jug") == 0 && JUG_LEVEL_CHECK) jug = r;
    }
  }

  ctl.tick(now, clk, plants, jug);

  // Relays: apply the one channel the controller wants; check the expander every second.
  static uint64_t last_verify = 0;
  if (test_channel && (now >= test_until || ctl.relay() != 0)) stopPumpTest(now >= test_until ? "time" : "watering started");
  bool hw_ok = relays::set(test_channel ? test_channel : ctl.relay());
  if (now - last_verify >= 1000) {
    last_verify = now;
    hw_ok = relays::verify() && hw_ok;
  }
  ctl.hardwareFault(!hw_ok, now);
  if (!hw_ok) {
    stopPumpTest("relay fault");
    relays::set(0);
  }

  bool save = false;
  for (auto& e : ctl.takeEvents()) {
    publishEvent(e.kind, e.target, e.data);
    save = true;
  }

  net::poll([](const std::string& topic, const std::string& payload) {
    if (topic == "config/desired") onSettings(payload);
    else if (topic == "cmd") onCommand(payload);
  });

  // Telemetry once a minute, on the minute when the clock is known.
  static int64_t last_minute = -1;
  static uint64_t last_tele = 0;
  time_t ts = time(nullptr);
  if (clk.known ? (ts / 60 != last_minute) : (now - last_tele >= 60000)) {
    last_minute = ts / 60;
    last_tele = now;
    publishTelemetry(clk.known ? (ts / 60) * 60 : ts);
  }

  static uint64_t last_status = 0;
  if (net::takeReconnected() || now - last_status >= 30000) {
    last_status = now;
    publishStatus();
  }

  // Keep the RTC in step with NTP, hourly.
  static uint64_t last_rtc = 0;
  if (net::ntpSyncedRecently() && (last_rtc == 0 || now - last_rtc >= 3600000)) {
    last_rtc = now;
    rtc::write(time(nullptr));
  }

  static uint64_t last_save = 0;
  if (save || now - last_save >= 300000) {
    last_save = now;
    prefs.putString("state", ctl.saveState().c_str());
  }

  console();
  static uint64_t last_watch = 0;
  if (watching && now - last_watch >= 1000) {
    last_watch = now;
    Serial.printf("--- %s\n", isoUtc(time(nullptr)).c_str() + 11);
    printScales();
  }
  delay(100);
}
