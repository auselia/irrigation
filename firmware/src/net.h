// Ethernet, Wi-Fi, NTP and MQTT to the lab PC. MQTT runs in its own task. net::poll gives the messages to the loop.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
#pragma once
#include <functional>
#include <string>

namespace net {
void begin();
bool ethUp();
bool mqttUp();
std::string ip();
bool ntpSyncedRecently();  // an NTP sync within the last 24 h
bool wifiUp();
std::string wifiIp();
int wifiRssi();            // dBm, 0 when not connected
// Plain-HTTP check through Wi-Fi: 204 = real internet, 200/30x = captive portal, <0 = no route.
int internetCheck();

// QoS 1, queued while disconnected (in RAM, up to a limit). Returns false if dropped.
bool publish(const char* subtopic, const std::string& payload, bool retain = false);
// Calls handler(subtopic, payload) for each message received since the last poll.
void poll(const std::function<void(const std::string&, const std::string&)>& handler);
// Fires once after every (re)connection, from the main loop: publish retained status etc.
bool takeReconnected();
}  // namespace net
