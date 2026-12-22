// Reads the scales and the RS485 sensors in their own task, and keeps the scale calibration.
// Author: Nicolás Villegas Castillo - Universidad de los Andes, after Matthias Ruhe's Pesas.cpp
#pragma once
#include <ArduinoJson.h>

#include <string>

#include "controller.h"

namespace sensors {

void begin();  // loads the calibration from flash, then starts the sensor task
void readings(rig::Reading plants[rig::kPlants], rig::Reading& jug);
void addTelemetry(JsonDocument& d);  // the "scales", "soil" and "air" parts of a telemetry message
void printScales();                  // one console line per scale
void printCalibration();             // the boot log of the scale pins and calibration
// Console calibration: what is "zero", "span" (with grams on the scale) or "clear". Returns the reply.
std::string calibrate(const char* target, const char* what, float grams, bool has_grams);

}  // namespace sensors
