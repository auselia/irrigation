// Parses the watering settings and checks the hard limits. See settings.h.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
#include "settings.h"

#include <ArduinoJson.h>

#include <cstdio>
#include <cstring>

namespace rig {

static const char* kPlantIds[kPlants] = {"p1", "p2", "p3", "p4", "p5"};
static const char* kTimerIds[kTimers] = {"em", "l40"};

const char* plantId(int i) { return (i >= 0 && i < kPlants) ? kPlantIds[i] : "?"; }
const char* timerId(int i) { return (i >= 0 && i < kTimers) ? kTimerIds[i] : "?"; }
int plantIndex(const std::string& id) {
  for (int i = 0; i < kPlants; i++) if (id == kPlantIds[i]) return i;
  return -1;
}
int timerIndex(const std::string& id) {
  for (int i = 0; i < kTimers; i++) if (id == kTimerIds[i]) return i;
  return -1;
}

int parseHHMM(const char* s) {
  if (!s || strlen(s) != 5 || s[2] != ':') return -1;
  for (int i : {0, 1, 3, 4}) if (s[i] < '0' || s[i] > '9') return -1;
  int h = (s[0] - '0') * 10 + (s[1] - '0');
  int m = (s[3] - '0') * 10 + (s[4] - '0');
  if (h > 23 || m > 59) return -1;
  return h * 60 + m;
}

namespace {

std::string fmt(const char* f, const char* a, float lo, float hi) {
  char buf[96];
  snprintf(buf, sizeof buf, f, a, (double)lo, (double)hi);
  return buf;
}

// Reads a number in [lo, hi]. With optional, null or missing gives NAN. A missing required field keeps
// fallback. The website always sends every field, so the fallbacks matter only in the tests.
float num(JsonVariantConst v, const char* where, float lo, float hi, bool optional, float fallback,
          std::vector<std::string>& errors) {
  if (v.isNull()) {
    if (optional) return NAN;
    return fallback;
  }
  if (!v.is<float>() || v.is<bool>()) {
    errors.push_back(std::string(where) + " must be a number");
    return fallback;
  }
  float x = v.as<float>();
  if (!std::isfinite(x) || x < lo || x > hi) errors.push_back(fmt("%s outside %g to %g", where, lo, hi));
  return x;
}

int times(JsonVariantConst v, const char* where, uint16_t* out, std::vector<std::string>& errors) {
  if (v.isNull()) return 0;
  JsonArrayConst a = v.as<JsonArrayConst>();
  if (a.isNull()) {
    errors.push_back(std::string(where) + " must be a list of HH:MM");
    return 0;
  }
  int n = 0;
  for (JsonVariantConst t : a) {
    int m = parseHHMM(t.as<const char*>());
    if (m < 0) {
      errors.push_back(std::string(where) + " has a bad time");
      continue;
    }
    if (n >= kMaxTimes) {
      errors.push_back(std::string(where) + " has more than 8 times");
      break;
    }
    out[n++] = (uint16_t)m;
  }
  return n;
}

}  // namespace

bool parseSettings(const char* json, size_t len, Settings& out, std::vector<std::string>& errors) {
  JsonDocument doc;
  if (deserializeJson(doc, json, len) || !doc.is<JsonObjectConst>()) {
    errors.push_back("not a JSON object");
    return false;
  }
  JsonObjectConst root = doc.as<JsonObjectConst>();
  Settings s;
  s.version = root["version"] | 0;
  if (s.version <= 0) errors.push_back("version must be a positive number");

  JsonObjectConst plants = root["plants"];
  if (!plants.isNull()) {
    for (JsonPairConst kv : plants) {
      int i = plantIndex(kv.key().c_str());
      if (i < 0) {
        errors.push_back(std::string("unknown plant ") + kv.key().c_str());
        continue;
      }
      JsonObjectConst p = kv.value();
      PlantSettings& ps = s.plants[i];
      char w[40];
      auto where = [&](const char* f) { snprintf(w, sizeof w, "%s.%s", plantId(i), f); return (const char*)w; };
      ps.present = true;
      ps.enabled = p["enabled"] | true;
      const char* tr = p["treatment"] | "";
      if (strcmp(tr, "control") == 0) ps.control = true;
      else if (strcmp(tr, "drought") == 0) ps.control = false;
      else errors.push_back(std::string(plantId(i)) + ".treatment must be control or drought");
      ps.target_g = num(p["target_g"], where("target_g"), limits::kTargetMin, limits::kTargetMax, true, NAN, errors);
      ps.trigger_deficit_g = num(p["trigger_deficit_g"], where("trigger_deficit_g"), limits::kDeficitMin, limits::kDeficitMax, false, 40, errors);
      ps.tolerance_g = num(p["tolerance_g"], where("tolerance_g"), limits::kTolMin, limits::kTolMax, false, 5, errors);
      ps.max_dose_ml = num(p["max_dose_ml"], where("max_dose_ml"), limits::kDoseMin, limits::kDoseMax, false, 150, errors);
      ps.max_daily_ml = num(p["max_daily_ml"], where("max_daily_ml"), 0, limits::kDailyMax, false, 800, errors);
      ps.pump_ml_per_s = num(p["pump_ml_per_s"], where("pump_ml_per_s"), 0.01f, limits::kFlowMax, true, NAN, errors);
      ps.n_schedule = times(p["schedule"], where("schedule"), ps.schedule, errors);
      ps.on_deficit = p["on_deficit"] | true;
      ps.timer_s = num(p["timer_s"], where("timer_s"), 0, limits::kTimerMax, true, 0, errors);
      if (std::isnan(ps.timer_s)) ps.timer_s = 0;
      JsonObjectConst sc = p["scale"];
      if (!sc.isNull()) {
        float z = num(sc["zero_raw"], where("scale.zero_raw"), -1e6f, 1e6f, false, NAN, errors);
        float g = num(sc["g_per_count"], where("scale.g_per_count"), -1e6f, 1e6f, false, NAN, errors);
        if (std::isfinite(z) && std::isfinite(g) && g != 0) ps.scale = {true, z, g};
        else errors.push_back(std::string(plantId(i)) + ".scale needs zero_raw and a non-zero g_per_count");
      }
    }
  }

  JsonObjectConst timers = root["timers"];
  if (!timers.isNull()) {
    for (JsonPairConst kv : timers) {
      int i = timerIndex(kv.key().c_str());
      if (i < 0) {
        errors.push_back(std::string("unknown timer group ") + kv.key().c_str());
        continue;
      }
      JsonObjectConst t = kv.value();
      TimerSettings& ts = s.timers[i];
      std::string w = std::string(timerId(i)) + ".";
      ts.present = true;
      ts.enabled = t["enabled"] | false;
      ts.n_times = times(t["times"], (w + "times").c_str(), ts.times, errors);
      ts.duration_s = num(t["duration_s"], (w + "duration_s").c_str(), 0, limits::kTimerMax, false, 0, errors);
      ts.pump_ml_per_s = num(t["pump_ml_per_s"], (w + "pump_ml_per_s").c_str(), 0.01f, limits::kFlowMax, true, NAN, errors);
    }
  }

  JsonObjectConst sf = root["safety"];
  s.safety.settle_s = num(sf["settle_s"], "safety.settle_s", limits::kSettleMin, limits::kSettleMax, false, 60, errors);
  s.safety.max_pulse_s = num(sf["max_pulse_s"], "safety.max_pulse_s", limits::kPulseMin, limits::kPulseMax, false, 30, errors);
  s.safety.stale_after_s = num(sf["stale_after_s"], "safety.stale_after_s", limits::kStaleMin, limits::kStaleMax, false, 180, errors);
  s.safety.jug_low_g = num(sf["jug_low_g"], "safety.jug_low_g", 0, limits::kTargetMax, false, 2000, errors);

  if (!errors.empty()) return false;
  out = s;
  return true;
}

}  // namespace rig
