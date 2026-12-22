// The MQTT messages of docs/CONTRACT.md: events, status and telemetry out, settings and commands in.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
#pragma once
#include <ctime>
#include <string>

namespace messages {

void begin();  // makes a new boot id
void event(const std::string& kind, const std::string& target, const std::string& data);
void status();
void telemetry(time_t ts);
// Handles one received message. topic is "config/desired" or "cmd", without the prefix.
void handle(const std::string& topic, const std::string& payload);

}  // namespace messages
