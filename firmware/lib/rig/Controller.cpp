#include "Controller.h"

#include <ArduinoJson.h>

#include <algorithm>
#include <cmath>

namespace rig {

static int relay_map[kPlants + kTimers] = {1, 2, 5, 6, 7, 3, 4};

int plantRelay(int plant) { return (plant >= 0 && plant < kPlants) ? relay_map[plant] : 0; }
int timerRelay(int timer) { return (timer >= 0 && timer < kTimers) ? relay_map[kPlants + timer] : 0; }

bool setRelayMap(const int (&map)[kPlants + kTimers]) {
  bool used[9] = {};
  for (int ch : map) {
    if (ch < 1 || ch > 8 || used[ch]) return false;
    used[ch] = true;
  }
  for (int i = 0; i < kPlants + kTimers; i++) relay_map[i] = map[i];
  return true;
}

namespace {
std::string json(const JsonDocument& d) {
  std::string out;
  serializeJson(d, out);
  return out;
}
float round1(float x) { return std::round(x * 10.0f) / 10.0f; }
bool fresh(const Reading& r, uint64_t now, float stale_s) {
  return r.valid && now >= r.at_ms && (now - r.at_ms) <= (uint64_t)(stale_s * 1000.0f);
}
}  // namespace

Controller::Controller() {
  for (auto& row : fired_) for (auto& d : row) d = -1;
}

// ---------------- alarms and events ----------------

void Controller::emit(const std::string& kind, const std::string& target, const std::string& data) {
  events_.push_back({kind, target, data.empty() ? "{}" : data});
}

bool Controller::has(const std::string& target, const std::string& code) const {
  for (const auto& a : alarms_) if (a.target == target && a.code == code) return true;
  return false;
}

void Controller::raise(const std::string& target, const std::string& code, const std::string& message) {
  if (has(target, code)) return;
  alarms_.push_back({target, code});
  JsonDocument d;
  d["code"] = code;
  d["message"] = message;
  emit("alarm", target, json(d));
}

void Controller::clear(const std::string& target, const std::string& code) {
  auto it = std::find_if(alarms_.begin(), alarms_.end(),
                         [&](const Alarm& a) { return a.target == target && a.code == code; });
  if (it == alarms_.end()) return;
  alarms_.erase(it);
  JsonDocument d;
  d["code"] = code;
  emit("alarm_clear", target, json(d));
}

bool Controller::plantLocked(int i) const {
  const std::string id = plantId(i);
  return has(id, "stale_data") || has(id, "no_weight_gain") || has(id, "pump_overrun") || jugLow();
}

// A plant watered by time doesn't need its scale, so a stale scale doesn't block it.
bool Controller::timedLocked(int i) const {
  const std::string id = plantId(i);
  return has(id, "pump_overrun") || jugLow();
}

std::vector<std::string> Controller::lockouts() const {
  std::vector<std::string> out;
  for (int i = 0; i < kPlants; i++)
    if (s_.plants[i].present && (s_.plants[i].timed() ? timedLocked(i) : plantLocked(i))) out.push_back(plantId(i));
  for (int i = 0; i < kTimers; i++)
    if (s_.timers[i].present && (jugLow() || has(timerId(i), "pump_overrun"))) out.push_back(timerId(i));
  return out;
}

std::vector<std::pair<std::string, std::string>> Controller::activeAlarms() const {
  std::vector<std::pair<std::string, std::string>> out;
  for (const auto& a : alarms_) out.push_back({a.target, a.code});
  return out;
}

std::vector<Event> Controller::takeEvents() {
  std::vector<Event> out;
  out.swap(events_);
  return out;
}

float Controller::deliveredToday(const std::string& target) const {
  int p = plantIndex(target);
  if (p >= 0) return daily_[p];
  int t = timerIndex(target);
  return t >= 0 ? daily_[kPlants + t] : 0;
}

// ---------------- settings ----------------

void Controller::apply(const Settings& s, uint64_t now_ms) {
  if (job_.kind != Job::None) finish(now_ms, "aborted");
  queue_.clear();
  s_ = s;
  // Alarms about plants or groups that are no longer configured would never clear.
  std::vector<Alarm> keep;
  for (const auto& a : alarms_) {
    int p = plantIndex(a.target), t = timerIndex(a.target);
    if ((p >= 0 && !s_.plants[p].present) || (t >= 0 && !s_.timers[t].present)) continue;
    keep.push_back(a);
  }
  alarms_.swap(keep);
}

void Controller::hardwareFault(bool failed, uint64_t now_ms) {
  if (failed && !fault_) {
    if (job_.kind != Job::None) finish(now_ms, "fault");
    queue_.clear();
    raise("system", "relay_fault", "relay driver (I2C expander) not answering");
  } else if (!failed && fault_) {
    clear("system", "relay_fault");
  }
  fault_ = failed;
  if (failed) relay_ = 0;
}

// ---------------- commands ----------------

std::string Controller::dose(const std::string& plant, float ml, int64_t issued_utc_s, const ClockInfo& clk) {
  if (!clk.known) return "clock_not_synced";
  int64_t age = clk.utc_s - issued_utc_s;
  if (age > kCommandMaxAgeS || age < -60) return "too_old";
  int i = plantIndex(plant);
  if (i < 0 || !s_.plants[i].present) return "unknown_plant";
  const PlantSettings& p = s_.plants[i];
  if (!p.enabled || std::isnan(p.pump_ml_per_s)) return "not_configured";
  if (!(ml >= limits::kDoseMin && ml <= limits::kDoseMax)) return "bad_amount";
  if (plantLocked(i) || fault_) return "locked_out";
  if (daily_[i] >= p.max_daily_ml) return "daily_cap";
  if (queued(Request::Plant, i) || (job_.kind == Job::Plant && job_.idx == i)) return "busy";
  enqueue({Request::Plant, i, "manual", std::min(ml, p.max_dose_ml), 0});
  return "";
}

std::string Controller::resetAlarm(const std::string& target, const std::string& code) {
  // Only latched alarms can be reset by a person; the others clear when the cause is gone.
  if (code != "no_weight_gain" && code != "pump_overrun") return "not_resettable";
  if (!has(target, code)) return "not_active";
  clear(target, code);
  return "";
}

// ---------------- queue ----------------

bool Controller::queued(Request::Kind k, int idx) const {
  for (const auto& r : queue_) if (r.kind == k && r.idx == idx) return true;
  return false;
}

void Controller::enqueue(const Request& r) {
  if (queued(r.kind, r.idx)) return;
  if (r.kind == Request::Plant && job_.kind == Job::Plant && job_.idx == r.idx) return;
  if (r.kind == Request::PlantTimed && job_.kind == Job::PlantTimed && job_.idx == r.idx) return;
  if (r.kind == Request::Timer && job_.kind == Job::Timer && job_.idx == r.idx) return;
  queue_.push_back(r);
}

// ---------------- the tick ----------------

void Controller::tick(uint64_t now, const ClockInfo& clk, const Reading plants[kPlants], const Reading& jug) {
  // New local day: daily totals and daily_cap alarms start over.
  if (clk.known && clk.day != day_) {
    for (auto& d : daily_) d = 0;
    for (int i = 0; i < kPlants; i++) clear(plantId(i), "daily_cap");
    day_ = clk.day;
  }

  // Stale data per configured plant.
  for (int i = 0; i < kPlants; i++) {
    if (!s_.plants[i].present || !s_.plants[i].enabled) {
      clear(plantId(i), "stale_data");
      continue;
    }
    if (fresh(plants[i], now, s_.safety.stale_after_s)) clear(plantId(i), "stale_data");
    else raise(plantId(i), "stale_data", "no recent reading from the scale");
  }

  // Jug level (only once the jug scale exists).
  if (fresh(jug, now, s_.safety.stale_after_s)) {
    if (jug.grams < s_.safety.jug_low_g) raise("system", "jug_low", "water jug is low");
    else if (jug.grams >= s_.safety.jug_low_g + kJugHysteresisG) clear("system", "jug_low");
  }

  if (fault_) {
    relay_ = 0;
    return;
  }

  scheduleAndDeficit(now, clk, plants);

  if (job_.kind == Job::Plant) stepPlant(now, plants[job_.idx]);
  else if (job_.kind == Job::Timer) stepTimer(now);
  else if (job_.kind == Job::PlantTimed) stepPlantTimed(now, plants[job_.idx]);
  if (job_.kind == Job::None) startNext(now, plants);

  // Last line of defence: a relay may never stay on past its own limit, whatever the state.
  if (relay_ != 0) {
    float limit_s = (job_.kind == Job::Timer        ? s_.timers[job_.idx].duration_s
                     : job_.kind == Job::PlantTimed ? job_.run_s
                                                    : s_.safety.max_pulse_s) +
                    2.0f;
    if (now - job_.relay_on_at > (uint64_t)(limit_s * 1000.0f)) {
      std::string target = job_.kind == Job::Timer ? timerId(job_.idx) : plantId(job_.idx);
      raise(target, "pump_overrun", "pump stayed on past its limit");
      finish(now, "fault");
    }
  }
}

void Controller::scheduleAndDeficit(uint64_t now, const ClockInfo& clk, const Reading plants[kPlants]) {
  // Schedules need the local time. A slot fires once per day, within 10 minutes of its time
  // (so a slow tick or a short reboot doesn't skip it).
  if (clk.known && clk.minute >= 0) {
    auto due = [&](uint16_t slot) { return clk.minute >= slot && clk.minute < slot + 10; };
    for (int i = 0; i < kPlants; i++) {
      const PlantSettings& p = s_.plants[i];
      if (!p.canWater() && !p.timed()) continue;
      for (int j = 0; j < p.n_schedule; j++) {
        if (due(p.schedule[j]) && fired_[i][j] != clk.day) {
          fired_[i][j] = clk.day;
          enqueue({p.canWater() ? Request::Plant : Request::PlantTimed, i, "schedule", 0, now});
        }
      }
    }
    for (int t = 0; t < kTimers; t++) {
      const TimerSettings& g = s_.timers[t];
      if (!g.present || !g.enabled || g.duration_s <= 0) continue;
      for (int j = 0; j < g.n_times; j++) {
        if (due(g.times[j]) && fired_[kPlants + t][j] != clk.day) {
          fired_[kPlants + t][j] = clk.day;
          enqueue({Request::Timer, t, "schedule", 0, now});
        }
      }
    }
  }

  // Deficit: weight dropped trigger_deficit_g below target (stable reading, not right after a watering).
  for (int i = 0; i < kPlants; i++) {
    const PlantSettings& p = s_.plants[i];
    const Reading& r = plants[i];
    if (!p.canWater() || !p.on_deficit || !fresh(r, now, s_.safety.stale_after_s) || !r.stable) continue;
    if (ended_once_[i] && now - last_end_[i] < kDeficitCooldownMs) continue;
    if (r.grams < p.target_g - p.trigger_deficit_g) enqueue({Request::Plant, i, "deficit", 0, now});
  }
}

bool Controller::startNext(uint64_t now, const Reading plants[kPlants]) {
  while (!queue_.empty()) {
    Request q = queue_.front();
    if (q.kind == Request::Timer) {
      queue_.erase(queue_.begin());
      const TimerSettings& g = s_.timers[q.idx];
      if (!g.present || !g.enabled || g.duration_s <= 0 || jugLow() || has(timerId(q.idx), "pump_overrun")) continue;
      job_ = Job();
      job_.kind = Job::Timer;
      job_.idx = q.idx;
      job_.reason = q.reason;
      job_.phase_end = now + (uint64_t)(g.duration_s * 1000.0f);
      job_.relay_on_at = now;
      relay_ = timerRelay(q.idx);
      JsonDocument d;
      d["reason"] = q.reason;
      emit("watering_start", timerId(q.idx), json(d));
      return true;
    }

    if (q.kind == Request::PlantTimed) {
      queue_.erase(queue_.begin());
      const PlantSettings& p = s_.plants[q.idx];
      if (!p.timed() || timedLocked(q.idx)) continue;
      const Reading& r = plants[q.idx];
      job_ = Job();
      job_.kind = Job::PlantTimed;
      job_.idx = q.idx;
      job_.reason = q.reason;
      job_.run_s = p.timer_s;
      job_.had_weight = r.valid;
      job_.w_start = job_.w_last = r.grams;
      job_.phase_end = now + (uint64_t)(p.timer_s * 1000.0f);
      job_.relay_on_at = now;
      relay_ = plantRelay(q.idx);
      JsonDocument d;
      d["reason"] = q.reason;
      d["mode"] = "timer";
      if (r.valid) d["weight_before_g"] = round1(r.grams);
      emit("watering_start", plantId(q.idx), json(d));
      return true;
    }

    const PlantSettings& p = s_.plants[q.idx];
    const Reading& r = plants[q.idx];
    bool manual = q.reason == "manual";
    bool allowed = p.present && p.enabled && !std::isnan(p.pump_ml_per_s) && (manual || !std::isnan(p.target_g)) &&
                   !plantLocked(q.idx);
    if (!allowed) {
      queue_.erase(queue_.begin());
      continue;
    }
    // Wait for a stable reading, but not forever (someone may be leaning on the pot).
    if (!r.stable) {
      if (now - q.queued_ms > 5 * 60 * 1000) {
        queue_.erase(queue_.begin());
        raise(plantId(q.idx), "unstable_scale", "scale not stable long enough to start watering");
        continue;
      }
      return false;
    }
    clear(plantId(q.idx), "unstable_scale");
    queue_.erase(queue_.begin());

    float left_today = p.max_daily_ml - daily_[q.idx];
    if (left_today <= 0) {
      raise(plantId(q.idx), "daily_cap", "daily water maximum reached");
      continue;
    }
    float goal = manual ? std::min(q.ml, p.max_dose_ml) : std::min(p.target_g - r.grams, p.max_dose_ml);
    if (!manual && p.target_g - r.grams <= p.tolerance_g) continue;  // nothing to do
    goal = std::min(goal, left_today);
    if (goal <= 0) continue;

    job_ = Job();
    job_.kind = Job::Plant;
    job_.idx = q.idx;
    job_.reason = q.reason;
    job_.manual = manual;
    job_.goal_ml = goal;
    job_.w_start = job_.w_last = r.grams;
    JsonDocument d;
    d["reason"] = q.reason;
    d["weight_before_g"] = round1(r.grams);
    emit("watering_start", plantId(q.idx), json(d));
    startPulse(now, goal);
    return true;
  }
  return false;
}

void Controller::startPulse(uint64_t now, float remaining_ml) {
  const PlantSettings& p = s_.plants[job_.idx];
  // Aim short of the remaining amount while it is large, then finish with a top-up.
  float ml = remaining_ml > 3 * p.tolerance_g ? 0.7f * remaining_ml : remaining_ml;
  float secs = std::min(std::max(ml / p.pump_ml_per_s, 0.2f), s_.safety.max_pulse_s);
  job_.phase = Job::Pulse;
  job_.pulse_s = secs;
  job_.w_before_pulse = job_.w_last;
  job_.phase_end = now + (uint64_t)(secs * 1000.0f);
  job_.relay_on_at = now;
  job_.pulses++;
  relay_ = plantRelay(job_.idx);
}

void Controller::stepPlant(uint64_t now, const Reading& r) {
  const PlantSettings& p = s_.plants[job_.idx];
  if (!fresh(r, now, s_.safety.stale_after_s)) {
    finish(now, "stale_data");
    return;
  }
  if (job_.phase == Job::Pulse) {
    if (now < job_.phase_end) return;
    relay_ = 0;
    job_.pump_s += job_.pulse_s;
    job_.expected_ml += job_.pulse_s * p.pump_ml_per_s;
    job_.phase = Job::Settle;
    job_.phase_end = now + (uint64_t)(s_.safety.settle_s * 1000.0f);
    job_.settle_waits = 0;
    return;
  }

  // Settle: wait, then weigh. An unstable reading gets up to 6 extra 10 s waits.
  if (now < job_.phase_end) return;
  if (!r.stable || r.at_ms < job_.phase_end - (uint64_t)(s_.safety.settle_s * 500.0f)) {
    if (++job_.settle_waits > 6) {
      raise(plantId(job_.idx), "unstable_scale", "scale did not settle after a pulse");
      finish(now, "fault");
      return;
    }
    job_.phase_end = now + 10000;
    return;
  }

  float gain = r.grams - job_.w_before_pulse;
  job_.w_last = r.grams;
  job_.gained_g += gain;
  daily_[job_.idx] += std::max(0.0f, gain);

  // Pumped a meaningful amount but the pot didn't get heavier: empty jug, clog, loose tube.
  if (job_.expected_ml >= std::max(20.0f, 3 * p.tolerance_g) && job_.gained_g < 0.3f * job_.expected_ml) {
    raise(plantId(job_.idx), "no_weight_gain", "pumped but the weight did not rise");
    finish(now, "no_gain");
    return;
  }

  float net = r.grams - job_.w_start;
  if (!job_.manual && r.grams >= p.target_g - p.tolerance_g) return finish(now, "target_reached");
  if (job_.manual && net >= job_.goal_ml - p.tolerance_g) return finish(now, "dose_done");
  if (daily_[job_.idx] >= p.max_daily_ml) {
    raise(plantId(job_.idx), "daily_cap", "daily water maximum reached");
    return finish(now, "daily_cap");
  }
  // Dose cap: delivered enough, too many pulses, or pumped 1.5x longer than the dose should take.
  float max_pump_s = job_.goal_ml / p.pump_ml_per_s * 1.5f + 1.0f;
  if (net >= p.max_dose_ml - p.tolerance_g || job_.pulses >= kMaxPulses || job_.pump_s >= max_pump_s) {
    return finish(now, "dose_cap");
  }
  float remaining = job_.manual ? job_.goal_ml - net : std::min(p.target_g - r.grams, job_.goal_ml - net);
  remaining = std::min(remaining, p.max_daily_ml - daily_[job_.idx]);
  if (remaining <= 0) return finish(now, "dose_cap");
  startPulse(now, remaining);
}

void Controller::stepPlantTimed(uint64_t now, const Reading& r) {
  if (r.valid) {
    job_.w_last = r.grams;
    if (!job_.had_weight) {
      job_.had_weight = true;
      job_.w_start = r.grams;
    }
  }
  if (now < job_.phase_end) return;
  finish(now, "done");
}

void Controller::stepTimer(uint64_t now) {
  if (now < job_.phase_end) return;
  finish(now, "done");
}

void Controller::finish(uint64_t now, const char* stop) {
  relay_ = 0;
  JsonDocument d;
  if (job_.kind == Job::Plant) {
    if (job_.phase == Job::Pulse) {  // stopped mid-pulse: count the time it actually ran
      float ran = (float)(now - job_.relay_on_at) / 1000.0f;
      job_.pump_s += std::min(ran, job_.pulse_s);
    }
    d["pump_s"] = round1(job_.pump_s);
    d["pulses"] = job_.pulses;
    d["weight_before_g"] = round1(job_.w_start);
    d["weight_after_g"] = round1(job_.w_last);
    d["delivered_g"] = round1(std::max(0.0f, job_.w_last - job_.w_start));
    d["stop"] = stop;
    emit("watering_end", plantId(job_.idx), json(d));
    last_end_[job_.idx] = now;
    ended_once_[job_.idx] = true;
  } else if (job_.kind == Job::PlantTimed) {
    const PlantSettings& p = s_.plants[job_.idx];
    float ran = std::min((float)(now - job_.relay_on_at) / 1000.0f, job_.run_s);
    d["mode"] = "timer";
    d["pump_s"] = round1(ran);
    // The weight change right after pumping is only indicative (the pot hasn't settled).
    if (job_.had_weight) {
      d["weight_before_g"] = round1(job_.w_start);
      d["weight_after_g"] = round1(job_.w_last);
    }
    if (!std::isnan(p.pump_ml_per_s)) {
      float ml = ran * p.pump_ml_per_s;
      d["delivered_ml_est"] = round1(ml);
      daily_[job_.idx] += ml;
    }
    d["stop"] = stop;
    emit("watering_end", plantId(job_.idx), json(d));
    last_end_[job_.idx] = now;
    ended_once_[job_.idx] = true;
  } else if (job_.kind == Job::Timer) {
    const TimerSettings& g = s_.timers[job_.idx];
    float ran = std::min((float)(now - job_.relay_on_at) / 1000.0f, g.duration_s);
    d["pump_s"] = round1(ran);
    if (!std::isnan(g.pump_ml_per_s)) {
      float ml = ran * g.pump_ml_per_s;
      d["delivered_ml_est"] = round1(ml);
      daily_[kPlants + job_.idx] += ml;
    }
    d["stop"] = stop;
    emit("watering_end", timerId(job_.idx), json(d));
  }
  job_ = Job();
}

// ---------------- persistence ----------------

std::string Controller::saveState() const {
  JsonDocument d;
  d["day"] = day_;
  JsonArray daily = d["daily"].to<JsonArray>();
  for (float v : daily_) daily.add(round1(v));
  JsonArray fired = d["fired"].to<JsonArray>();
  for (const auto& row : fired_) {
    JsonArray r = fired.add<JsonArray>();
    for (int32_t v : row) r.add(v);
  }
  JsonArray latched = d["latched"].to<JsonArray>();
  for (const auto& a : alarms_) {
    if (a.code != "no_weight_gain" && a.code != "pump_overrun") continue;
    JsonObject o = latched.add<JsonObject>();
    o["t"] = a.target;
    o["c"] = a.code;
  }
  return json(d);
}

void Controller::loadState(const std::string& text) {
  JsonDocument d;
  if (deserializeJson(d, text)) return;
  day_ = d["day"] | -1;
  int i = 0;
  for (JsonVariant v : d["daily"].as<JsonArray>()) if (i < kPlants + kTimers) daily_[i++] = v | 0.0f;
  i = 0;
  for (JsonVariant row : d["fired"].as<JsonArray>()) {
    if (i >= kPlants + kTimers) break;
    int j = 0;
    for (JsonVariant v : row.as<JsonArray>()) if (j < kMaxTimes) fired_[i][j++] = v | -1;
    i++;
  }
  // Latched alarms come back silently (they were already reported before the reboot).
  for (JsonVariant a : d["latched"].as<JsonArray>()) {
    std::string t = a["t"] | "", c = a["c"] | "";
    if (!t.empty() && !c.empty() && !has(t, c)) alarms_.push_back({t, c});
  }
}

}  // namespace rig
