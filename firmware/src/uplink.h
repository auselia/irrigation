// Sends samples, events and status straight to the website over Wi-Fi, without the lab PC.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
// It calls the same bridge-sync function as the lab PC (docs/CONTRACT.md section 3), once a minute.
#pragma once
#include <functional>
#include <string>

namespace uplink {

void begin();  // takes the buffers from PSRAM and starts the upload task

// Copies of what goes out on MQTT. Each takes the JSON text of that message.
void telemetry(const std::string& msg);
void event(const std::string& msg);
void status(const std::string& msg);
void applied(const std::string& msg);
void result(const std::string& msg);

// Calls handler(subtopic, payload) for settings ("config/desired") and commands ("cmd") that came
// from the website, like net::poll.
void poll(const std::function<void(const std::string&, const std::string&)>& handler);

bool up();             // the last upload worked, less than 3 minutes ago
std::string report();  // one line for the serial console
}  // namespace uplink
