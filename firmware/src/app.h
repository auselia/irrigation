// State and helpers that the firmware modules share. The state is defined in app.cpp.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
#pragma once
#include <Preferences.h>

#include <cstdint>
#include <ctime>
#include <string>

#include "controller.h"

namespace app {

constexpr const char* kFirmware = "0.1.0";
// A clock before 2026-01-01 is not set yet.
constexpr time_t kValidAfter = 1767225600;

extern rig::Controller ctl;      // the watering logic
extern Preferences prefs;        // flash storage, namespace "rig"
extern int32_t applied_version;  // the settings version that ctl runs

uint64_t nowMs();             // monotonic milliseconds since boot
std::string isoUtc(time_t t);  // "2026-12-22T14:05:00Z"
rig::ClockInfo clockInfo();   // local day and minute, for the watering times

}  // namespace app
