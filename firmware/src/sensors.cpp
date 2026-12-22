// Reads the scales and the RS485 sensors in their own task, and keeps the scale calibration.
// Author: Nicolás Villegas Castillo - Universidad de los Andes, after Matthias Ruhe's Pesas.cpp
#include "sensors.h"

#include <Arduino.h>
#include <esp_timer.h>

#include <cmath>
#include <cstring>
#include <mutex>

#include "app.h"
#include "modbus.h"
#include "scale.h"
#include "site_config.h"

namespace sensors {
namespace {

struct ScaleCfg {
  int pin;
  const char* target;
  float zero_mv;  // grams = (mV - zero_mv) * g_per_mv
  float g_per_mv;
};
// Converts Matthias's calibration (kg = (V - V0) / slope) to the firmware's form.
constexpr ScaleCfg scale(int pin, const char* target, double v0_volts, double slope_v_per_kg) {
  return {pin, target, float(v0_volts) * 1000.0f, 1.0f / float(slope_v_per_kg)};
}
const ScaleCfg kScales[] = {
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
const SoilCfg kSoil[] = {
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
constexpr int kNumScales = sizeof(kScales) / sizeof(kScales[0]);
constexpr int kNumSoil = sizeof(kSoil) / sizeof(kSoil[0]);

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

// The sensor task writes these and the main loop reads them, so both hold mu.
std::mutex mu;
ScaleState scales[kNumScales];
SoilState soil[kNumSoil];
AirState air;
// Calibration from the serial console. It replaces site_config.h, and the settings replace it.
float cal_zero[kNumScales], cal_gpm[kNumScales];

// Calibration for scale i, in order of precedence: settings, serial console, site_config.h.
void calFor(int i, float& zero, float& gpm) {
  zero = cal_zero[i];
  gpm = cal_gpm[i];
  int p = rig::plantIndex(kScales[i].target);
  if (p >= 0) {
    const rig::ScaleCal& sc = app::ctl.settings().plants[p].scale;
    if (sc.set) {
      zero = sc.zero_raw;
      gpm = sc.g_per_count;
    }
  }
}

std::string calKey(const char* target) { return std::string("cal_") + target; }

void task(void*) {
  uint64_t last_bus = 0;
  for (;;) {
    for (int i = 0; i < kNumScales; i++) {
      // The ESP32 ADC is noisy (about 20 mV per sample here), so each reading averages many samples.
      // The average spans SCALE_AVERAGE_MS, a whole number of mains cycles, so hum cancels.
      uint32_t sum = 0, n = 0;
      uint64_t start = esp_timer_get_time();
      while (esp_timer_get_time() - start < SCALE_AVERAGE_MS * 1000) {
        sum += analogReadMilliVolts(kScales[i].pin);
        n++;
        delayMicroseconds(50);
      }
      float mv = n ? sum / (float)n : 0;
      std::lock_guard<std::mutex> lock(mu);
      // Near 0 V or the rail: the amplifier is unplugged or saturated.
      scales[i].ok = mv > 20 && mv < 3100;
      scales[i].last_mv = mv;
      if (scales[i].ok) scales[i].filter.push(mv, app::nowMs());
      else scales[i].filter.reset();
    }
    if (app::nowMs() - last_bus >= 10000) {
      last_bus = app::nowMs();
      uint16_t r[3];
      AirState a;
      // XY-MD02: input registers 1-2, temperature and humidity in tenths.
      if (modbus::read(AIR_ADDRESS, 4, 0x0001, 2, r)) a = {true, (int16_t)r[0] / 10.0f, r[1] / 10.0f};
      SoilState so[kNumSoil];
      // CWT soil THC-S: holding registers 0-2, moisture and temperature in tenths, EC in uS/cm.
      for (int i = 0; i < kNumSoil; i++)
        if (modbus::read(kSoil[i].addr, 3, 0x0000, 3, r)) so[i] = {true, r[0] / 10.0f, (int16_t)r[1] / 10.0f, (float)r[2]};
      std::lock_guard<std::mutex> lock(mu);
      air = a;
      for (int i = 0; i < kNumSoil; i++) soil[i] = so[i];
    }
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

}  // namespace

void begin() {
  for (int i = 0; i < kNumScales; i++) {
    cal_zero[i] = kScales[i].zero_mv;
    cal_gpm[i] = kScales[i].g_per_mv;
    float pair[2];
    if (app::prefs.getBytes(calKey(kScales[i].target).c_str(), pair, sizeof pair) == sizeof pair) {
      cal_zero[i] = pair[0];
      cal_gpm[i] = pair[1];
    }
  }
  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);
  modbus::begin(9600);
  xTaskCreatePinnedToCore(task, "sensors", 8192, nullptr, 2, nullptr, 0);
}

void readings(rig::Reading plants[rig::kPlants], rig::Reading& jug) {
  std::lock_guard<std::mutex> lock(mu);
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

void addTelemetry(JsonDocument& d) {
  std::lock_guard<std::mutex> lock(mu);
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
}

void printScales() {
  std::lock_guard<std::mutex> lock(mu);
  for (int i = 0; i < kNumScales; i++) {
    float zero, gpm;
    calFor(i, zero, gpm);
    float raw = scales[i].filter.raw();
    Serial.printf("%s: %.2f mV (now %.1f) -> %.1f g %s | zero %.2f, %.4f g/mV\n", kScales[i].target, raw,
                  scales[i].last_mv, rig::toGrams(raw, zero, gpm), scales[i].filter.stable(gpm) ? "stable" : "unstable",
                  zero, gpm);
  }
}

void printCalibration() {
  for (int i = 0; i < kNumScales; i++)
    Serial.printf("scale GPIO%d = %s: zero %.1f mV, %.3f g/mV\n", kScales[i].pin, kScales[i].target, cal_zero[i], cal_gpm[i]);
}

std::string calibrate(const char* target, const char* what, float grams, bool has_grams) {
  int i = -1;
  for (int k = 0; k < kNumScales; k++) if (strcmp(kScales[k].target, target) == 0) i = k;
  if (i < 0) return "unknown scale";
  float raw;
  {
    std::lock_guard<std::mutex> lock(mu);
    raw = scales[i].filter.raw();
  }
  char msg[64];
  if (strcmp(what, "zero") == 0) {
    cal_zero[i] = raw;
    snprintf(msg, sizeof msg, "%s zero = %.2f mV (saved)", target, raw);
  } else if (strcmp(what, "span") == 0 && has_grams && grams > 0 && std::fabs(raw - cal_zero[i]) > 1) {
    cal_gpm[i] = grams / (raw - cal_zero[i]);
    snprintf(msg, sizeof msg, "%s %.4f g/mV (saved)", target, cal_gpm[i]);
  } else if (strcmp(what, "clear") == 0) {
    cal_zero[i] = kScales[i].zero_mv;
    cal_gpm[i] = kScales[i].g_per_mv;
    snprintf(msg, sizeof msg, "%s back to site_config.h", target);
  } else {
    return "usage: cal <p1|p2|..> zero | cal <id> span <grams on the scale> | cal <id> clear";
  }
  float pair[2] = {cal_zero[i], cal_gpm[i]};
  app::prefs.putBytes(calKey(target).c_str(), pair, sizeof pair);
  return msg;
}

}  // namespace sensors
