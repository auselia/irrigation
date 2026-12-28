// Settings of the lab rig (December 2026): network, scales, relays and RS485 addresses. Values only.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
// in: secrets.h (the passwords, git-ignored)
#pragma once

#include "secrets.h"

// Network. The lab switch has no DHCP server and no router, so the controller uses a static address.
// Internet traffic goes over Wi-Fi (2.4 GHz only). Remove STATIC_IP to use DHCP.
#define STATIC_IP "192.168.1.50"
#define STATIC_GATEWAY "0.0.0.0"
#define STATIC_SUBNET "255.255.255.0"
#define WIFI_SSID "wifi-campus"

// MQTT broker on the lab PC (microelectronica-win).
#define MQTT_URI "mqtt://192.168.1.126:1883"
#define MQTT_USER "controller"
#define MQTT_PREFIX "auselia/rig1/"

// The website (Supabase project auselia-irrigation). The Wi-Fi uplink calls its bridge-sync function.
#define SUPABASE_URL "https://ufyhqqkstlzpwzndnkyx.supabase.co"

// Time. The lab PC is the NTP server for the switch, and the AE system uses the same source.
// Watering times are local. Everything logged is UTC.
#define NTP_SERVER_1 "192.168.1.126"
#define NTP_SERVER_2 "time.google.com"
#define LOCAL_TZ "<-04>4<-03>,M9.1.6/24,M4.1.6/24"  // Chile: UTC-4, UTC-3 from September to April

// Scales on the ADC header. Calibration by Matthias Ruhe (0 kg and 5 kg): kg = (V - V0) / SLOPE,
// V0 in volts and SLOPE in V/kg. His scale names: P1 = jug, P2 = control, P3 = Hope (drought).
#define SCALE1_GPIO 1
#define SCALE1_TARGET "jug"
#define SCALE1_V0 0.4069
#define SCALE1_SLOPE 0.02800
#define SCALE2_GPIO 2
#define SCALE2_TARGET "p2"
#define SCALE2_V0 0.3099
#define SCALE2_SLOPE 0.03097
#define SCALE3_GPIO 3
#define SCALE3_TARGET "p3"
#define SCALE3_V0 0.4018
#define SCALE3_SLOPE 0.03700

// Each reading averages the ADC for this time. 200 ms is 10 cycles of 50 Hz mains, so hum cancels.
#define SCALE_AVERAGE_MS 200
// A pot is stable when its filtered window spans at most this many grams. Measured filtered noise:
// about 15 g (P2) and 8 g (P3). Someone who touches a pot moves it by hundreds of grams.
#define SCALE_STABLE_BAND_G 60
// 1: a low jug weight stops the pumps. 0 while the jug scale does not respond to load.
#define JUG_LEVEL_CHECK 0

// Relay channel (1-8) of each pump, as wired. P1, P4 and P5 have no pump. They get spare channels,
// because each channel can drive only one pump.
#define RELAY_L40 1  // big plants, 5 x 40 L pots
#define RELAY_P2 2   // control plant
#define RELAY_P3 3   // Hope, drought
#define RELAY_EM 4   // small plants, 10 x 12 L pots
#define RELAY_P1 5
#define RELAY_P4 6
#define RELAY_P5 7

// RS485 Modbus addresses. All devices use 9600 baud, 8N1.
#define AIR_ADDRESS 1  // XY-MD02 temperature and humidity
#define SOIL1_ADDRESS 2
#define SOIL1_PLANT "p2"
#define SOIL2_ADDRESS 3
#define SOIL2_PLANT "p3"
