// The controller's alarms, events and lockouts.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
#include <ArduinoJson.h>

#include <algorithm>

#include "controller.h"
#include "controller_util.h"

namespace rig {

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

}  // namespace rig
