// Unit tests of the watering logic, the settings parser, the scale filter, the date conversion,
// the sample row and the record ring.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
// usage: make fw-test
#include <unity.h>

#include <cstring>
#include <string>

#include "civil_time.h"
#include "controller.h"
#include "record_ring.h"
#include "sample_row.h"
#include "scale.h"
#include "settings.h"

using namespace rig;

static const char* kSettings = R"({
  "version": 7,
  "plants": {
    "p1": {"enabled": true, "treatment": "control", "target_g": 2150, "trigger_deficit_g": 40,
           "tolerance_g": 5, "max_dose_ml": 150, "max_daily_ml": 400, "pump_ml_per_s": 2.0,
           "schedule": ["06:00", "14:00"], "on_deficit": true},
    "p2": {"enabled": true, "treatment": "drought", "target_g": null, "trigger_deficit_g": 40,
           "tolerance_g": 5, "max_dose_ml": 150, "max_daily_ml": 400, "pump_ml_per_s": null,
           "schedule": ["06:00"], "on_deficit": true}
  },
  "timers": {"em": {"enabled": true, "times": ["07:00"], "duration_s": 60, "pump_ml_per_s": 2.1},
             "l40": {"enabled": false, "times": [], "duration_s": 0}},
  "safety": {"settle_s": 60, "max_pulse_s": 30, "stale_after_s": 180, "jug_low_g": 2000}
})";

static Settings settings() {
  Settings s;
  std::vector<std::string> errs;
  TEST_ASSERT_TRUE_MESSAGE(parseSettings(kSettings, strlen(kSettings), s, errs), errs.empty() ? "" : errs[0].c_str());
  return s;
}

// A tiny simulated rig: pot weights that change when the relay is on.
struct Sim {
  Controller c;
  Reading plants[kPlants];
  Reading jug;
  ClockInfo clk{true, 1796000000, 100, 9 * 60};  // 09:00 local, day 100
  uint64_t now = 1000;
  float weight[kPlants] = {2000, 1800, 0, 0, 0};
  float flow_real = 2.0f;  // g/s actually delivered when a relay is on (0 = empty jug)
  int relay_seconds[9] = {};
  int max_on_together = 0;

  Sim() {
    c.apply(settings(), now);
    for (auto& r : plants) r = Reading();
    refresh();
  }
  void refresh() {
    for (int i = 0; i < kPlants; i++) plants[i] = {i < 2, weight[i], true, now};
  }
  // Advance in 1 s steps.
  void run(int seconds) {
    for (int k = 0; k < seconds; k++) {
      now += 1000;
      if (now % 60000 == 0) clk.minute = (clk.minute + 1) % 1440;
      clk.utc_s++;
      int ch = c.relay();
      if (ch) {
        relay_seconds[ch]++;
        if (ch == 1) weight[0] += flow_real;
        if (ch == 2) weight[1] += flow_real;
      }
      refresh();
      c.tick(now, clk, plants, jug);
    }
  }
  std::vector<Event> events() { return c.takeEvents(); }
  static bool hasEvent(const std::vector<Event>& ev, const char* kind, const char* target, const char* in = nullptr) {
    for (const auto& e : ev)
      if (e.kind == kind && e.target == target && (!in || e.data.find(in) != std::string::npos)) return true;
    return false;
  }
};

void test_settings_parse() {
  Settings s = settings();
  TEST_ASSERT_EQUAL(7, s.version);
  TEST_ASSERT_TRUE(s.plants[0].canWater());
  TEST_ASSERT_FALSE(s.plants[1].canWater());  // target and flow not measured yet
  TEST_ASSERT_EQUAL(2, s.plants[0].n_schedule);
  TEST_ASSERT_EQUAL(14 * 60, s.plants[0].schedule[1]);
  TEST_ASSERT_TRUE(s.timers[0].enabled);
}

void test_settings_reject_whole_document() {
  std::string bad(kSettings);
  bad.replace(bad.find("\"max_dose_ml\": 150"), 18, "\"max_dose_ml\": 900");
  bad.replace(bad.find("\"14:00\""), 7, "\"25:00\"");
  Settings s = settings();
  s.version = 1;
  std::vector<std::string> errs;
  TEST_ASSERT_FALSE(parseSettings(bad.c_str(), bad.size(), s, errs));
  TEST_ASSERT_EQUAL(1, s.version);  // untouched
  TEST_ASSERT_EQUAL(2, (int)errs.size());
}

void test_settings_reject_garbage() {
  Settings s;
  std::vector<std::string> errs;
  TEST_ASSERT_FALSE(parseSettings("nope", 4, s, errs));
  const char* nov = R"({"plants":{},"timers":{},"safety":{"settle_s":60,"max_pulse_s":30,"stale_after_s":180,"jug_low_g":0}})";
  errs.clear();
  TEST_ASSERT_FALSE(parseSettings(nov, strlen(nov), s, errs));  // no version
  const char* pulse = R"({"version":2,"plants":{},"timers":{},"safety":{"settle_s":60,"max_pulse_s":120,"stale_after_s":180,"jug_low_g":0}})";
  errs.clear();
  TEST_ASSERT_FALSE(parseSettings(pulse, strlen(pulse), s, errs));
}

void test_deficit_waters_to_target_in_pulses() {
  Sim sim;  // p1 at 2000 g, target 2150, deficit 40 -> waters
  sim.run(1);
  auto ev = sim.events();
  TEST_ASSERT_TRUE(Sim::hasEvent(ev, "watering_start", "p1", "\"deficit\""));
  TEST_ASSERT_EQUAL(1, sim.c.relay());
  sim.run(600);
  ev = sim.events();
  TEST_ASSERT_TRUE(Sim::hasEvent(ev, "watering_end", "p1", "\"target_reached\""));
  TEST_ASSERT_EQUAL(0, sim.c.relay());
  TEST_ASSERT_FLOAT_WITHIN(10, 2150, sim.weight[0]);
  TEST_ASSERT_TRUE(sim.weight[0] <= 2150 + 5);  // never overshoots by more than the tolerance
  TEST_ASSERT_TRUE(sim.relay_seconds[1] <= 30 * 12);
}

void test_never_two_relays_and_pulse_cap() {
  Sim sim;
  sim.c.dose("p1", 150, sim.clk.utc_s, sim.clk);
  // Watch every second: the controller only ever reports one channel, and no single pulse
  // runs longer than max_pulse_s (30 s).
  int streak = 0, longest = 0;
  for (int k = 0; k < 900; k++) {
    sim.run(1);
    streak = sim.c.relay() ? streak + 1 : 0;
    longest = streak > longest ? streak : longest;
  }
  TEST_ASSERT_TRUE(longest <= 30);
}

void test_no_weight_gain_locks_out() {
  Sim sim;
  sim.flow_real = 0;  // empty jug / loose tube
  sim.run(400);
  auto ev = sim.events();
  TEST_ASSERT_TRUE(Sim::hasEvent(ev, "alarm", "p1", "no_weight_gain"));
  TEST_ASSERT_TRUE(Sim::hasEvent(ev, "watering_end", "p1", "\"no_gain\""));
  auto locks = sim.c.lockouts();
  TEST_ASSERT_EQUAL(1, (int)locks.size());
  TEST_ASSERT_EQUAL_STRING("p1", locks[0].c_str());
  // Stays locked: no new watering, even though it is still below target.
  sim.run(3600);
  TEST_ASSERT_FALSE(Sim::hasEvent(sim.events(), "watering_start", "p1"));
  TEST_ASSERT_EQUAL_STRING("locked_out", sim.c.dose("p1", 50, sim.clk.utc_s, sim.clk).c_str());
  // Until a person resets it.
  sim.flow_real = 2.0f;
  TEST_ASSERT_EQUAL_STRING("", sim.c.resetAlarm("p1", "no_weight_gain").c_str());
  sim.run(25 * 60);
  TEST_ASSERT_TRUE(Sim::hasEvent(sim.events(), "watering_end", "p1", "target_reached"));
}

void test_stale_data_stops_and_blocks() {
  Sim sim;
  sim.run(1);  // watering started
  TEST_ASSERT_EQUAL(1, sim.c.relay());
  // Scale goes silent: readings keep their old timestamp.
  uint64_t frozen = sim.now;
  for (int k = 0; k < 200; k++) {
    sim.now += 1000;
    sim.plants[0].at_ms = frozen;
    sim.c.tick(sim.now, sim.clk, sim.plants, sim.jug);
  }
  TEST_ASSERT_EQUAL(0, sim.c.relay());
  auto ev = sim.events();
  TEST_ASSERT_TRUE(Sim::hasEvent(ev, "alarm", "p1", "stale_data"));
  // Data back: the alarm clears by itself.
  sim.run(2);
  TEST_ASSERT_TRUE(Sim::hasEvent(sim.events(), "alarm_clear", "p1", "stale_data"));
}

void test_daily_cap() {
  Sim sim;
  sim.weight[0] = 1500;  // far below target: each watering is capped at 150, the day at 400
  sim.run(4 * 3600);
  TEST_ASSERT_TRUE(sim.c.deliveredToday("p1") <= 400 + 5);
  TEST_ASSERT_TRUE(Sim::hasEvent(sim.events(), "alarm", "p1", "daily_cap"));
  // Next local day: counters reset, the alarm clears and watering resumes.
  sim.clk.day++;
  sim.run(25 * 60);
  auto ev = sim.events();
  TEST_ASSERT_TRUE(Sim::hasEvent(ev, "alarm_clear", "p1", "daily_cap"));
  TEST_ASSERT_TRUE(Sim::hasEvent(ev, "watering_start", "p1"));
}

void test_unmeasured_plant_never_waters() {
  Sim sim;
  sim.weight[0] = 2150;  // p1 at target
  sim.weight[1] = 500;   // p2 very dry, but no target/flow yet
  sim.run(3600);
  TEST_ASSERT_EQUAL(0, sim.relay_seconds[2]);
  TEST_ASSERT_EQUAL_STRING("not_configured", sim.c.dose("p2", 50, sim.clk.utc_s, sim.clk).c_str());
}

void test_schedule_fires_once_per_day() {
  Sim sim;
  sim.weight[0] = 2130;  // within deficit band: only the schedule waters
  sim.clk.minute = 13 * 60 + 59;
  sim.run(15 * 60);
  auto ev = sim.events();
  int starts = 0;
  for (const auto& e : ev) if (e.kind == "watering_start" && e.target == "p1") starts++;
  TEST_ASSERT_EQUAL(1, starts);
  TEST_ASSERT_TRUE(Sim::hasEvent(ev, "watering_start", "p1", "schedule"));
}

void test_timer_group_runs_for_duration() {
  Sim sim;
  sim.weight[0] = 2150;
  sim.clk.minute = 7 * 60;
  sim.run(120);
  TEST_ASSERT_EQUAL(60, sim.relay_seconds[3]);
  TEST_ASSERT_TRUE(Sim::hasEvent(sim.events(), "watering_end", "em", "delivered_ml_est"));
}

void test_commands_refused_when_old_or_bad() {
  Sim sim;
  sim.weight[0] = 2150;
  TEST_ASSERT_EQUAL_STRING("too_old", sim.c.dose("p1", 50, sim.clk.utc_s - 121, sim.clk).c_str());
  TEST_ASSERT_EQUAL_STRING("bad_amount", sim.c.dose("p1", 500, sim.clk.utc_s, sim.clk).c_str());
  ClockInfo unknown;
  TEST_ASSERT_EQUAL_STRING("clock_not_synced", sim.c.dose("p1", 50, 0, unknown).c_str());
  TEST_ASSERT_EQUAL_STRING("", sim.c.dose("p1", 50, sim.clk.utc_s - 30, sim.clk).c_str());
  sim.run(300);
  auto ev = sim.events();
  TEST_ASSERT_TRUE(Sim::hasEvent(ev, "watering_start", "p1", "manual"));
  TEST_ASSERT_TRUE(Sim::hasEvent(ev, "watering_end", "p1", "dose_done"));
  TEST_ASSERT_FLOAT_WITHIN(8, 2200, sim.weight[0]);
}

void test_jug_low_blocks_pumping() {
  Sim sim;
  sim.jug = {true, 1500, true, sim.now};
  for (int k = 0; k < 120; k++) {
    sim.jug.at_ms = sim.now + 1000;
    sim.run(1);
  }
  TEST_ASSERT_EQUAL(0, sim.relay_seconds[1]);
  TEST_ASSERT_TRUE(Sim::hasEvent(sim.events(), "alarm", "system", "jug_low"));
}

void test_relay_fault_stops_everything() {
  Sim sim;
  sim.run(1);
  TEST_ASSERT_EQUAL(1, sim.c.relay());
  sim.c.hardwareFault(true, sim.now);
  sim.run(5);
  TEST_ASSERT_EQUAL(0, sim.c.relay());
  TEST_ASSERT_EQUAL_STRING("locked_out", sim.c.dose("p1", 50, sim.clk.utc_s, sim.clk).c_str());
}

void test_state_survives_reboot() {
  Sim sim;
  sim.flow_real = 0;
  sim.run(400);  // latches no_weight_gain
  std::string saved = sim.c.saveState();
  Controller fresh;
  fresh.apply(settings(), 0);
  fresh.loadState(saved);
  auto locks = fresh.lockouts();
  TEST_ASSERT_EQUAL(1, (int)locks.size());
}

void test_new_settings_abort_running_watering() {
  Sim sim;
  sim.run(1);
  TEST_ASSERT_EQUAL(1, sim.c.relay());
  sim.c.apply(settings(), sim.now);
  TEST_ASSERT_EQUAL(0, sim.c.relay());
  TEST_ASSERT_TRUE(Sim::hasEvent(sim.events(), "watering_end", "p1", "aborted"));
}

void test_relay_map_validation() {
  const int dup[kPlants + kTimers] = {1, 1, 5, 6, 7, 3, 4};
  const int out_of_range[kPlants + kTimers] = {1, 2, 5, 6, 9, 3, 4};
  TEST_ASSERT_FALSE(setRelayMap(dup));
  TEST_ASSERT_FALSE(setRelayMap(out_of_range));
  TEST_ASSERT_EQUAL(1, plantRelay(0));
  const int swapped[kPlants + kTimers] = {8, 1, 2, 6, 7, 3, 4};
  TEST_ASSERT_TRUE(setRelayMap(swapped));
  TEST_ASSERT_EQUAL(1, plantRelay(1));
  const int back[kPlants + kTimers] = {1, 2, 5, 6, 7, 3, 4};
  TEST_ASSERT_TRUE(setRelayMap(back));
}

void test_timed_plants_and_groups_in_turn() {
  // The rig as configured on 2026-12-16: every circuit 60 s, morning and afternoon, 5 min apart.
  const char* js = R"({"version": 4,
    "plants": {
      "p2": {"enabled": true, "treatment": "control", "target_g": null, "timer_s": 60, "pump_ml_per_s": null,
             "trigger_deficit_g": 60, "tolerance_g": 20, "max_dose_ml": 150, "max_daily_ml": 800,
             "schedule": ["08:05", "18:05"], "on_deficit": true},
      "p3": {"enabled": true, "treatment": "drought", "target_g": null, "timer_s": 60, "pump_ml_per_s": null,
             "trigger_deficit_g": 60, "tolerance_g": 20, "max_dose_ml": 150, "max_daily_ml": 400,
             "schedule": ["08:10", "18:10"], "on_deficit": true}},
    "timers": {"l40": {"enabled": true, "times": ["08:00", "18:00"], "duration_s": 60},
               "em":  {"enabled": true, "times": ["08:15", "18:15"], "duration_s": 60}},
    "safety": {"settle_s": 60, "max_pulse_s": 30, "stale_after_s": 180, "jug_low_g": 2000}})";
  Settings s;
  std::vector<std::string> errs;
  TEST_ASSERT_TRUE_MESSAGE(parseSettings(js, strlen(js), s, errs), errs.empty() ? "" : errs[0].c_str());
  TEST_ASSERT_TRUE(s.plants[1].timed());
  Sim sim;
  sim.c.apply(s, sim.now);
  sim.clk.minute = 7 * 60 + 59;
  // The scales go silent: a timed plant doesn't need them.
  for (int k = 0; k < 25 * 60; k++) {
    sim.now += 1000;
    if (sim.now % 60000 == 0) sim.clk.minute++;
    sim.clk.utc_s++;
    int ch = sim.c.relay();
    if (ch) sim.relay_seconds[ch]++;
    sim.c.tick(sim.now, sim.clk, sim.plants, sim.jug);
  }
  TEST_ASSERT_EQUAL(60, sim.relay_seconds[4]);  // l40 (CH4 in the default map)
  TEST_ASSERT_EQUAL(60, sim.relay_seconds[2]);  // p2
  TEST_ASSERT_EQUAL(60, sim.relay_seconds[5]);  // p3
  TEST_ASSERT_EQUAL(60, sim.relay_seconds[3]);  // em
  auto ev = sim.events();
  TEST_ASSERT_TRUE(Sim::hasEvent(ev, "watering_end", "p2", "\"mode\":\"timer\""));
  // Not again the same morning.
  sim.run(30 * 60);
  TEST_ASSERT_EQUAL(60, sim.relay_seconds[2]);
}

void test_timed_plant_blocked_by_jug_low() {
  const char* js = R"({"version": 5, "plants": {"p2": {"enabled": true, "treatment": "control", "target_g": null,
    "timer_s": 60, "schedule": ["08:05"]}}, "timers": {},
    "safety": {"settle_s": 60, "max_pulse_s": 30, "stale_after_s": 180, "jug_low_g": 2000}})";
  Settings s;
  std::vector<std::string> errs;
  TEST_ASSERT_TRUE(parseSettings(js, strlen(js), s, errs));
  Sim sim;
  sim.c.apply(s, sim.now);
  sim.clk.minute = 8 * 60 + 4;
  for (int k = 0; k < 300; k++) {
    sim.jug = {true, 500, true, sim.now + 1000};
    sim.run(1);
  }
  TEST_ASSERT_EQUAL(0, sim.relay_seconds[2]);
}

void test_civil_time() {
  // Expected values from Python's datetime.
  TEST_ASSERT_EQUAL_INT64(0, daysFromCivil(1970, 1, 1));
  TEST_ASSERT_EQUAL_INT64(11016, daysFromCivil(2000, 2, 29));
  TEST_ASSERT_EQUAL_INT64(11017, daysFromCivil(2000, 3, 1));
  TEST_ASSERT_EQUAL_INT64(20809, daysFromCivil(2026, 12, 22));
  TEST_ASSERT_EQUAL_INT64(20819, daysFromCivil(2027, 1, 1));
  TEST_ASSERT_EQUAL_INT64(1795961100, parseIso8601("2026-11-29T14:05:00Z"));
  TEST_ASSERT_EQUAL_INT64(1795961100, parseIso8601("2026-11-29T14:05:00.123+00:00"));
  TEST_ASSERT_EQUAL_INT64(1795961100, parseIso8601("2026-11-29T11:05:00-03:00"));
  TEST_ASSERT_EQUAL_INT64(1795961100, parseIso8601("2026-11-29T14:05:00"));
  TEST_ASSERT_EQUAL_INT64(0, parseIso8601("yesterday"));
  TEST_ASSERT_EQUAL_INT64(0, parseIso8601(nullptr));
}

void test_scale_filter() {
  ScaleFilter f(15);
  for (int i = 0; i < 10; i++) f.push(i == 3 ? 900.0f : 500.0f + (i % 2) * 0.2f, i);  // one spike
  TEST_ASSERT_FLOAT_WITHIN(0.2, 500.1, f.raw());
  TEST_ASSERT_TRUE(f.stable(35.7f));  // 0.2 mV spread * 35.7 g/mV = 7 g
  for (int i = 0; i < 10; i++) f.push(500.0f + i * 2.0f, 20 + i);  // drifting 2 mV/s
  TEST_ASSERT_FALSE(f.stable(35.7f));
  TEST_ASSERT_FLOAT_WITHIN(0.01, 1785.0, toGrams(456.9f, 406.9f, 35.7f));
}

// The row must match the bridge's flatten() in server/bridge/auselia_bridge/columns.py.
// The expected row is that function's output for the same message.
static void test_sample_row_matches_bridge() {
  const char* msg =
      R"({"ts":"2026-12-28T18:07:00Z","scales":{"jug":{"ok":true,"raw":1256.67,"weight_g":21992.9,"stable":true},)"
      R"("p2":{"ok":true,"raw":515.99,"weight_g":3687.1,"stable":false},"p3":{"ok":false}},)"
      R"("soil":{"p2":{"ok":true,"moisture_pct":41.2,"t_c":19,"ec_us_cm":194},"p3":{"ok":false}},)"
      R"("air":{"ok":true,"t_c":21.6,"rh_pct":46.1},"relays":{"p1":false,"p2":true,"em":false},"lockouts":["p2","p3"]})";
  const char* expected =
      R"({"data":{"air_rh_pct":46.1,"air_t_c":21.6,"air_vpd_kpa":1.391,"jug_raw":1256.67,"jug_weight_g":21992.9,)"
      R"("lockouts":"p2;p3","p2_raw":515.99,"p2_soil_ec_us_cm":194,"p2_soil_moisture_pct":41.2,"p2_soil_t_c":19,)"
      R"("p2_stable":false,"p2_weight_g":3687.1,"p3_raw":null,"p3_soil_ec_us_cm":null,"p3_soil_moisture_pct":null,)"
      R"("p3_soil_t_c":null,"p3_stable":null,"p3_weight_g":null,"relay_em":false,"relay_p1":false,"relay_p2":true},)"
      R"("ts":"2026-12-28T18:07:00Z"})";
  JsonDocument in, out, want;
  TEST_ASSERT_FALSE(deserializeJson(in, msg));
  TEST_ASSERT_FALSE(deserializeJson(want, expected));
  sampleRow(in.as<JsonVariantConst>(), out.to<JsonObject>());
  TEST_ASSERT_EQUAL_STRING(want["ts"], out["ts"]);
  JsonObjectConst got = out["data"].as<JsonObjectConst>();
  TEST_ASSERT_EQUAL(want["data"].size(), got.size());
  for (JsonPairConst kv : want["data"].as<JsonObjectConst>()) {
    std::string a, b;
    serializeJson(kv.value(), a);
    serializeJson(got[kv.key()], b);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(a.c_str(), b.c_str(), kv.key().c_str());
  }
}

static void test_record_ring() {
  uint8_t buf[64];
  RecordRing r(buf, sizeof buf);
  uint64_t first;
  TEST_ASSERT_FALSE(r.push(std::string(61, 'x')));  // bigger than the ring with its 4-byte length
  for (int i = 0; i < 5; i++) TEST_ASSERT_TRUE(r.push("rec" + std::to_string(i)));  // 8 bytes each
  auto b = r.peek(3, 1000, first);
  TEST_ASSERT_EQUAL(3, b.size());
  TEST_ASSERT_EQUAL_STRING("rec0", b[0].c_str());
  TEST_ASSERT_EQUAL(0, first);
  // Full: 5 more push out the 2 oldest (8 records of 8 bytes fit in 64).
  for (int i = 5; i < 10; i++) r.push("rec" + std::to_string(i));
  TEST_ASSERT_EQUAL(8, r.count());
  TEST_ASSERT_EQUAL(2, r.dropped());
  // The ack of the 3 sent before covers the 2 already dropped, and removes rec2.
  r.ack(first, b.size());
  b = r.peek(100, 1000, first);
  TEST_ASSERT_EQUAL(7, b.size());
  TEST_ASSERT_EQUAL(3, first);
  TEST_ASSERT_EQUAL_STRING("rec3", b[0].c_str());
  TEST_ASSERT_EQUAL_STRING("rec9", b[6].c_str());
  // The byte limit still lets one record through.
  TEST_ASSERT_EQUAL(1, r.peek(100, 1, first).size());
  TEST_ASSERT_EQUAL(2, r.peek(100, 8, first).size());
  r.ack(first, 7);
  TEST_ASSERT_EQUAL(0, r.count());
  TEST_ASSERT_EQUAL(0, r.bytes());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_settings_parse);
  RUN_TEST(test_settings_reject_whole_document);
  RUN_TEST(test_settings_reject_garbage);
  RUN_TEST(test_deficit_waters_to_target_in_pulses);
  RUN_TEST(test_never_two_relays_and_pulse_cap);
  RUN_TEST(test_no_weight_gain_locks_out);
  RUN_TEST(test_stale_data_stops_and_blocks);
  RUN_TEST(test_daily_cap);
  RUN_TEST(test_unmeasured_plant_never_waters);
  RUN_TEST(test_schedule_fires_once_per_day);
  RUN_TEST(test_timer_group_runs_for_duration);
  RUN_TEST(test_commands_refused_when_old_or_bad);
  RUN_TEST(test_jug_low_blocks_pumping);
  RUN_TEST(test_relay_fault_stops_everything);
  RUN_TEST(test_state_survives_reboot);
  RUN_TEST(test_new_settings_abort_running_watering);
  RUN_TEST(test_relay_map_validation);
  RUN_TEST(test_civil_time);
  RUN_TEST(test_timed_plants_and_groups_in_turn);
  RUN_TEST(test_timed_plant_blocked_by_jug_low);
  RUN_TEST(test_scale_filter);
  RUN_TEST(test_sample_row_matches_bridge);
  RUN_TEST(test_record_ring);
  return UNITY_END();
}
