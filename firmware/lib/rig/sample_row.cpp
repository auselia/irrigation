// Telemetry message to sample row. See sample_row.h.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
#include "sample_row.h"

#include <cmath>
#include <string>

namespace rig {

double vpdKpa(double t_c, double rh_pct) {
  double es = 0.6108 * std::exp(17.27 * t_c / (t_c + 237.3));
  return std::round(es * (1 - rh_pct / 100) * 1000) / 1000;
}

namespace {

// A device without "ok" counts as working, as in the bridge.
bool ok(JsonVariantConst device) { return device["ok"] | true; }

// Copies a number, or writes null when the device failed or the value is missing.
void number(JsonObject data, const std::string& column, JsonVariantConst v, bool device_ok) {
  if (device_ok && v.is<double>() && !v.is<bool>() && std::isfinite(v.as<double>())) data[column] = v;
  else data[column] = nullptr;
}

}  // namespace

void sampleRow(JsonVariantConst msg, JsonObject out) {
  out["ts"] = msg["ts"];
  JsonObject data = out["data"].to<JsonObject>();

  for (JsonPairConst s : msg["scales"].as<JsonObjectConst>()) {
    std::string id = s.key().c_str();
    bool good = ok(s.value());
    number(data, id + "_raw", s.value()["raw"], good);
    number(data, id + "_weight_g", s.value()["weight_g"], good);
    // The jug has no stable flag in the CSV.
    if (id == "jug") continue;
    if (good && s.value()["stable"].is<bool>()) data[id + "_stable"] = s.value()["stable"].as<bool>();
    else data[id + "_stable"] = nullptr;
  }

  for (JsonPairConst s : msg["soil"].as<JsonObjectConst>()) {
    std::string id = s.key().c_str();
    bool good = ok(s.value());
    for (const char* k : {"moisture_pct", "t_c", "ec_us_cm"}) number(data, id + "_soil_" + k, s.value()[k], good);
  }

  JsonVariantConst air = msg["air"];
  if (air.is<JsonObjectConst>()) {
    bool good = ok(air);
    number(data, "air_t_c", air["t_c"], good);
    number(data, "air_rh_pct", air["rh_pct"], good);
    JsonVariantConst t = data["air_t_c"], rh = data["air_rh_pct"];
    if (t.isNull() || rh.isNull()) data["air_vpd_kpa"] = nullptr;
    else data["air_vpd_kpa"] = vpdKpa(t.as<double>(), rh.as<double>());
  }

  for (JsonPairConst r : msg["relays"].as<JsonObjectConst>()) {
    if (r.value().is<bool>()) data[std::string("relay_") + r.key().c_str()] = r.value().as<bool>();
  }

  JsonVariantConst lock = msg["lockouts"];
  if (lock.is<JsonArrayConst>()) {
    std::string joined;
    for (JsonVariantConst id : lock.as<JsonArrayConst>()) {
      if (!id.is<const char*>()) continue;
      if (!joined.empty()) joined += ";";
      joined += id.as<const char*>();
    }
    data["lockouts"] = joined;
  }
}

}  // namespace rig
