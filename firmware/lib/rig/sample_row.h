// Turns a telemetry message into the flat sample row of docs/CONTRACT.md section 2.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
// The lab PC bridge does the same in server/bridge/auselia_bridge/columns.py. Keep the two the same.
#pragma once
#include <ArduinoJson.h>

namespace rig {

// Vapour pressure deficit in kPa (Tetens), rounded to 3 decimals like the bridge and the website.
double vpdKpa(double t_c, double rh_pct);

// Writes {"ts": ..., "data": {column: value}} for one telemetry message into out.
// A device with "ok": false gives nulls. Fields that the message does not carry stay out.
void sampleRow(JsonVariantConst telemetry, JsonObject out);

}  // namespace rig
