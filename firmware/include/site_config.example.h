// Copy to include/site_config.h (git-ignored: it holds the MQTT password) and fill in.
#pragma once

// ---- Network: Ethernet (W5500), DHCP unless STATIC_IP is defined ----
// The lab switch has no DHCP server or router: use a static IP there, and the lab PC as NTP server.
// #define STATIC_IP      192, 168, 1, 60
// #define STATIC_GATEWAY 192, 168, 1, 1
// #define STATIC_SUBNET  255, 255, 255, 0
// #define STATIC_DNS     192, 168, 1, 1

// ---- Wi-Fi (optional): a second network next to Ethernet, for redundancy. 2.4 GHz only
// (ESP32-S3). Internet traffic leaves over Wi-Fi; the lab switch stays on Ethernet.
// #define WIFI_SSID     "wifi-campus"
// #define WIFI_PASSWORD "..."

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
// Matthias's bench calibration (0 kg and 5 kg), exactly as in his Pesas.cpp:
//   kg = (V - V0) / slope        with V0 in volts and slope in V/kg
// MATTHIAS(V0, slope) turns that into the firmware's form, grams = (mV - zero_mv) * g_per_mv.
#define MATTHIAS(v0_volts, slope_v_per_kg) (v0_volts) * 1000.0f, 1.0f / (slope_v_per_kg)
// {GPIO, what it weighs, calibration}. Matthias's scale names: P1 = jug, P2 = control, P3 = Hope.
#define SCALES { \
  {1, "jug", MATTHIAS(0.4069f, 0.02800f)}, \
  {2, "p2",  MATTHIAS(0.3099f, 0.03097f)}, \
  {3, "p3",  MATTHIAS(0.4018f, 0.03700f)}, \
}
// 1 = the jug scale's weight blocks the pumps when below safety.jug_low_g. Set 0 while the jug
// scale is not working (it is still read and logged, just not used for safety).
#define JUG_LEVEL_CHECK 1

// A pot counts as stable when the filtered window spans at most this many grams. Measured
// 2026-12-16 with 12 V on: filtered noise ~15 g sd (P2), ~8 g (P3), 60-90 s range 63 g / 32 g.
// 60 g still catches someone touching a pot (hundreds of grams).
#define SCALE_STABLE_BAND_G 60.0f

// ---- Relays: which channel (1-8) drives which pump, as wired (December 2026):
//   CH1 big plants (5 x 40 L pots)  -> l40     CH2 control plant -> p2
//   CH3 Hope, drought               -> p3      CH4 small plants (10 x 12 L pots) -> em
// Order: p1, p2, p3, p4, p5, em, l40. p1/p4/p5 have no pump yet (P1 is the jug); they get
// spare channels so the map stays one-to-one, and are never switched without settings.
#define RELAY_MAP { 5, 2, 3, 6, 7, 4, 1 }

// ---- RS485 Modbus devices (all 9600 8N1) ----
#define AIR_ADDRESS 1                                 // XY-MD02 temperature / humidity
#define SOIL_PROBES { {2, "p2"}, {3, "p3"} }          // CWT soil THC-S: address -> plant (P2 control, P3 Hope)
