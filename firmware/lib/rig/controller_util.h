// Small helpers that the controller_*.cpp files share. Internal to lib/rig.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
#pragma once
#include <ArduinoJson.h>

#include <cmath>
#include <string>

namespace rig {

inline std::string json(const JsonDocument& d) {
  std::string out;
  serializeJson(d, out);
  return out;
}

inline float round1(float x) { return std::round(x * 10.0f) / 10.0f; }

// An alarm that stays, through reboots too, until a person resets it.
inline bool latched(const std::string& code) { return code == "no_weight_gain" || code == "pump_overrun"; }

}  // namespace rig
