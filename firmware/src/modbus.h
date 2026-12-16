// Minimal Modbus RTU master on the board's RS485 port (UART1, TX 17, RX 18, automatic
// direction). One transaction at a time, called only from the sensor task.
#pragma once
#include <cstdint>

namespace modbus {
void begin(uint32_t baud = 9600);
// Reads `count` registers with function 3 (holding) or 4 (input). true when a valid reply
// (address, function, length and CRC all match) arrived within the timeout.
bool read(uint8_t addr, uint8_t fn, uint16_t start, uint16_t count, uint16_t* out, uint32_t timeout_ms = 300);
uint16_t crc(const uint8_t* buf, int len);
uint32_t errors();  // failed transactions since boot
}  // namespace modbus
