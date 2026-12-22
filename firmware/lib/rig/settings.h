// Parses the watering settings (docs/CONTRACT.md 1.4) and checks them against the hard limits below.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
#pragma once
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace rig {

constexpr int kPlants = 5;  // p1..p5
constexpr int kTimers = 2;  // em, l40
constexpr int kMaxTimes = 8;

const char* plantId(int i);   // "p1".."p5"
const char* timerId(int i);   // "em", "l40"
int plantIndex(const std::string& id);  // -1 if unknown
int timerIndex(const std::string& id);

// Hard limits. The website and the database check the same numbers, but these are the ones
// that protect the plants: they hold even if everything upstream is wrong.
namespace limits {
constexpr float kTargetMin = 100, kTargetMax = 30000;
constexpr float kDoseMin = 1, kDoseMax = 300;
constexpr float kDailyMax = 2000;
constexpr float kDeficitMin = 1, kDeficitMax = 2000;
constexpr float kTolMin = 1, kTolMax = 200;
constexpr float kFlowMax = 50;
constexpr float kTimerMax = 600;
constexpr float kPulseMin = 1, kPulseMax = 60;
constexpr float kSettleMin = 10, kSettleMax = 600;
constexpr float kStaleMin = 60, kStaleMax = 3600;
}  // namespace limits

struct ScaleCal {
  bool set = false;
  float zero_raw = 0;     // ADC reading (mV) with the empty pot holder
  float g_per_count = 0;  // grams per mV
};

struct PlantSettings {
  bool present = false;
  bool enabled = false;
  bool control = true;  // false = drought
  float target_g = NAN;       // NAN = not measured yet: never waters
  float trigger_deficit_g = 40;
  float tolerance_g = 5;
  float max_dose_ml = 150;
  float max_daily_ml = 800;
  float pump_ml_per_s = NAN;  // NAN = not measured yet: never waters
  uint16_t schedule[kMaxTimes] = {};  // minutes after local midnight
  int n_schedule = 0;
  bool on_deficit = true;
  // Fixed-time mode: while target_g is not set, each scheduled time runs the pump this many
  // seconds (0 = off). Lets a plant be watered by time before its target is measured.
  float timer_s = 0;
  ScaleCal scale;  // optional override of the compiled-in calibration

  bool canWater() const { return present && enabled && !std::isnan(target_g) && !std::isnan(pump_ml_per_s); }
  bool timed() const { return present && enabled && std::isnan(target_g) && timer_s > 0; }
};

struct TimerSettings {
  bool present = false;
  bool enabled = false;
  uint16_t times[kMaxTimes] = {};
  int n_times = 0;
  float duration_s = 0;
  float pump_ml_per_s = NAN;
};

struct Safety {
  float settle_s = 60;
  float max_pulse_s = 30;
  float stale_after_s = 180;
  float jug_low_g = 2000;
};

struct Settings {
  int32_t version = 0;
  PlantSettings plants[kPlants];
  TimerSettings timers[kTimers];
  Safety safety;
};

// Accepts or rejects the whole document. On success it fills out and returns true. Otherwise it does
// not change out, and errors lists every problem.
bool parseSettings(const char* json, size_t len, Settings& out, std::vector<std::string>& errors);

// "06:30" -> 390, or -1.
int parseHHMM(const char* s);

}  // namespace rig
