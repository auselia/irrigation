// Copy to include/site_config.h (git-ignored: it holds the MQTT password) and fill in.
#pragma once

// ---- Network: Ethernet (W5500), DHCP unless STATIC_IP is defined ----
// #define STATIC_IP      192, 168, 1, 60
// #define STATIC_GATEWAY 192, 168, 1, 1
// #define STATIC_SUBNET  255, 255, 255, 0
// #define STATIC_DNS     192, 168, 1, 1

// ---- MQTT broker on the lab PC (server/README.md) ----
#define MQTT_URI      "mqtt://192.168.1.10:1883"
#define MQTT_USER     "controller"
#define MQTT_PASSWORD "change-me"
#define MQTT_PREFIX   "auselia/rig1/"

// ---- Time: same NTP server as the AE acquisition system ----
#define NTP_SERVER_1 "pool.ntp.org"
#define NTP_SERVER_2 "time.google.com"
// Chile (America/Santiago): UTC-4, summer UTC-3 from the first Saturday of September to the
// first Saturday of April, both at 24:00. Only used for watering times; everything logged is UTC.
#define LOCAL_TZ "<-04>4<-03>,M9.1.6/24,M4.1.6/24"

// ---- Scales: analog outputs on the board's ADC header ----
// target: plant id ("p1".."p5") or "jug". Calibration as measured with known masses:
// grams = (millivolts - zero_mv) * g_per_mv. Values below from the colleague's bench
// calibration (0 kg and 5 kg): v0 0.4069 V / 0.02800 V/kg etc.
#define SCALES { \
  {1, "p1", 406.9f, 1000.0f / 28.00f}, \
  {2, "p2", 309.9f, 1000.0f / 30.97f}, \
  {3, "p3", 401.8f, 1000.0f / 37.00f}, \
}
// A pot counts as stable when the filtered window spans at most this many grams.
#define SCALE_STABLE_BAND_G 30.0f

// ---- RS485 Modbus devices (all 9600 8N1) ----
#define AIR_ADDRESS 1                                 // XY-MD02 temperature / humidity
#define SOIL_PROBES { {2, "p1"}, {3, "p2"} }          // CWT soil THC-S: address -> plant
