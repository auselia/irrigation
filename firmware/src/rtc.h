// Reads and sets the PCF85063 real-time clock. It holds UTC, so the time survives a reboot with no network.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
#pragma once
#include <ctime>

namespace rtc {
bool read(time_t& utc);   // false if the chip doesn't answer or its oscillator stopped
bool write(time_t utc);
}  // namespace rtc
