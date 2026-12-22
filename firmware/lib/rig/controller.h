// The watering logic. Plain C++ with no hardware and no clock, so the unit tests run it on a computer.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "settings.h"

namespace rig {

struct Reading {
  bool valid = false;  // false = sensor not answering
  float grams = 0;
  bool stable = false;
  uint64_t at_ms = 0;  // monotonic time of the reading
};

struct ClockInfo {
  bool known = false;  // NTP or RTC time available
  int64_t utc_s = 0;
  int32_t day = -1;     // local day number (any monotonic count of local days)
  int minute = -1;      // minutes since local midnight
};

struct Event {
  std::string kind, target, data;  // data is a JSON object
};

// Relay channel of each plant and timer group. The firmware sets the wiring from site_config.h at boot.
// Before that, the map is the brief's plan: p1-p5 on 1, 2, 5, 6, 7, em on 3, l40 on 4.
int plantRelay(int plant);
int timerRelay(int timer);
// map: p1-p5, then em and l40. Returns false and keeps the old map unless each entry is a different channel 1-8.
bool setRelayMap(const int (&map)[kPlants + kTimers]);

// Each tick, the firmware gives the controller the readings and the time. Then it asks which relay
// must be on and publishes the events. The safety rules (docs/brief.md section 4):
//   - At most one relay is on. No pulse is longer than safety.max_pulse_s.
//   - A weighed plant gets pulses. It is weighed again after it settles. It never gets more than
//     max_dose_ml for one watering or max_daily_ml for one local day.
//   - If the weight does not increase while the pump runs, the pump stops and the plant locks
//     (no_weight_gain) until a person resets it.
//   - Stale scale data stops the watering of that plant (stale_data clears itself).
//   - A low jug stops the pumps (jug_low clears itself).
//   - A disabled plant gets no water. A plant with no target_g or pump_ml_per_s gets water only
//     from its timer_s.
//   - The controller refuses a remote dose that is older than 120 s or that comes before the clock is set.
class Controller {
 public:
  static constexpr uint64_t kDeficitCooldownMs = 20 * 60 * 1000;  // after a watering ends
  static constexpr int64_t kCommandMaxAgeS = 120;
  static constexpr int kMaxPulses = 12;
  static constexpr float kJugHysteresisG = 200;

  Controller();

  // New settings. A watering in progress is stopped first (stop "aborted").
  void apply(const Settings& s, uint64_t now_ms);
  const Settings& settings() const { return s_; }

  void tick(uint64_t now_ms, const ClockInfo& clk, const Reading plants[kPlants], const Reading& jug);

  // 0 = all off, otherwise the one channel (1..8) that should be on.
  int relay() const { return relay_; }

  // Remote commands. Return "" when accepted, otherwise an error code for cmd/result.
  std::string dose(const std::string& plant, float ml, int64_t issued_utc_s, const ClockInfo& clk);
  std::string resetAlarm(const std::string& target, const std::string& code);

  // A relay driver failure (e.g. I2C): stop everything and lock all pumping until it clears.
  void hardwareFault(bool failed, uint64_t now_ms);

  std::vector<Event> takeEvents();
  std::vector<std::string> lockouts() const;  // plant/timer ids that may not be watered now
  std::vector<std::pair<std::string, std::string>> activeAlarms() const;
  bool busy() const { return job_.kind != Job::None; }

  // Survives reboots: daily totals, which schedule slots already ran today, latched alarms.
  std::string saveState() const;
  void loadState(const std::string& json);

  float deliveredToday(const std::string& target) const;

 private:
  struct Request {
    enum Kind { Plant, Timer, PlantTimed } kind;
    int idx;
    std::string reason;  // schedule | deficit | manual
    float ml;            // manual only
    uint64_t queued_ms;
  };
  struct Job {
    enum Kind { None, Plant, Timer, PlantTimed } kind = None;
    enum Phase { Pulse, Settle } phase = Pulse;
    int idx = -1;
    std::string reason;
    bool manual = false;
    float goal_ml = 0;
    float w_start = 0, w_last = 0, w_before_pulse = 0;
    float pump_s = 0, expected_ml = 0, gained_g = 0, pulse_s = 0, run_s = 0;
    bool had_weight = false;
    int pulses = 0, settle_waits = 0;
    uint64_t phase_end = 0, relay_on_at = 0;
  };
  struct Alarm {
    std::string target, code;
  };

  void raise(const std::string& target, const std::string& code, const std::string& message);
  void clear(const std::string& target, const std::string& code);
  bool has(const std::string& target, const std::string& code) const;
  bool plantLocked(int i) const;
  bool timedLocked(int i) const;
  bool jugLow() const { return has("system", "jug_low") || has("system", "relay_fault"); }
  void emit(const std::string& kind, const std::string& target, const std::string& data);
  void enqueue(const Request& r);
  bool queued(Request::Kind k, int idx) const;

  void scheduleAndDeficit(uint64_t now, const ClockInfo& clk, const Reading plants[kPlants]);
  bool startNext(uint64_t now, const Reading plants[kPlants]);
  void stepPlant(uint64_t now, const Reading& r);
  void stepTimer(uint64_t now);
  void stepPlantTimed(uint64_t now, const Reading& r);
  void startPulse(uint64_t now, float remaining_ml);
  void finish(uint64_t now, const char* stop);

  Settings s_;
  Job job_;
  std::vector<Request> queue_;
  std::vector<Alarm> alarms_;
  std::vector<Event> events_;
  int relay_ = 0;
  bool fault_ = false;

  int32_t day_ = -1;
  float daily_[kPlants + kTimers] = {};
  int32_t fired_[kPlants + kTimers][kMaxTimes];
  uint64_t last_end_[kPlants] = {};
  bool ended_once_[kPlants] = {};
};

}  // namespace rig
