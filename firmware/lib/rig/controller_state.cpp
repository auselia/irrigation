// What the controller keeps through a reboot: daily totals, the schedule slots done today, latched alarms.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
#include <ArduinoJson.h>

#include "controller.h"
#include "controller_util.h"

namespace rig {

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
  JsonArray kept = d["latched"].to<JsonArray>();
  for (const auto& a : alarms_) {
    if (!latched(a.code)) continue;
    JsonObject o = kept.add<JsonObject>();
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
  // Latched alarms come back with no new event. They were reported before the reboot.
  for (JsonVariant a : d["latched"].as<JsonArray>()) {
    std::string t = a["t"] | "", c = a["c"] | "";
    if (!t.empty() && !c.empty() && !has(t, c)) alarms_.push_back({t, c});
  }
}

}  // namespace rig
