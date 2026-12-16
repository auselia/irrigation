// PCF85063 real-time clock (I2C 0x51, shared bus with the relay expander). Holds UTC so the
// controller knows the time after a reboot without network.
#pragma once
#include <ctime>

namespace rtc {
bool read(time_t& utc);   // false if the chip doesn't answer or its oscillator stopped
bool write(time_t utc);
}  // namespace rtc
