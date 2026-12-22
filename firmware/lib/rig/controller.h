// The watering brain. Pure C++: no hardware, no clock of its own, so it runs the same in the
// unit tests on a computer as on the ESP32. The firmware feeds it readings and the time every
// tick, asks which relay should be on, and publishes the events it produces.
//
// Safety rules enforced here (docs/brief.md section 4, docs/CONTRACT.md 1.3/1.4):
//   - at most one relay on at a time; every pulse capped at safety.max_pulse_s
//   - weighed plants are dosed in pulses, re-weighed after settling, never above max_dose_ml
//     per watering or max_daily_ml per local day
//   - no weight gain while pumping -> stop, alarm no_weight_gain, plant locked until reset
//   - stale or missing scale data -> no watering for that plant (stale_data, clears itself)
//   - jug below safety.jug_low_g -> no pumping from the jug (jug_low, clears itself)
//   - a plant without target_g or pump_ml_per_s, or disabled, is never watered automatically
//   - remote doses older than 120 s, or without a synced clock, are refused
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

// Relay channel per plant / timer group. Default is the brief's relay plan (p1..p5 -> 1, 2, 5, 6, 7;
// em -> 3, l40 -> 4); the firmware sets the real wiring from its site config at boot.
int plantRelay(int plant);
int timerRelay(int timer);
// map: p1..p5 then em, l40. Rejected (returns false, keeps the old map) unless every entry is a
// distinct channel 1-8.
bool setRelayMap(const int (&map)[kPlants + kTimers]);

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
