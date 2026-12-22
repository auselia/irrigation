// A small Modbus RTU master on the RS485 port. See modbus.h.
// Author: Nicolás Villegas Castillo - Universidad de los Andes, after Matthias Ruhe's Sensores.cpp
#include "modbus.h"

#include <Arduino.h>

#include "board.h"

namespace modbus {
namespace {
HardwareSerial port(1);
uint32_t failures = 0;
}  // namespace

uint16_t crc(const uint8_t* buf, int len) {
  uint16_t c = 0xFFFF;
  for (int i = 0; i < len; i++) {
    c ^= buf[i];
    for (int b = 0; b < 8; b++) c = (c & 1) ? (c >> 1) ^ 0xA001 : c >> 1;
  }
  return c;
}

void begin(uint32_t baud) { port.begin(baud, SERIAL_8N1, board::kRs485Rx, board::kRs485Tx); }

bool read(uint8_t addr, uint8_t fn, uint16_t start, uint16_t count, uint16_t* out, uint32_t timeout_ms) {
  uint8_t req[8] = {addr, fn, (uint8_t)(start >> 8), (uint8_t)start, (uint8_t)(count >> 8), (uint8_t)count};
  uint16_t c = crc(req, 6);
  req[6] = c & 0xFF;
  req[7] = c >> 8;
  while (port.available()) port.read();  // drop anything stale on the bus
  port.write(req, 8);
  port.flush();

  const int want = 5 + 2 * count;
  uint8_t rx[64] = {};
  int n = 0;
  uint32_t t0 = millis();
  while (n < want && millis() - t0 < timeout_ms) {
    if (port.available()) rx[n++] = port.read();
    else delay(1);
    // A Modbus exception reply is 5 bytes: stop early.
    if (n == 5 && (rx[1] & 0x80)) break;
  }
  bool okFrame = n == want && rx[0] == addr && rx[1] == fn && rx[2] == 2 * count &&
                 crc(rx, n - 2) == (uint16_t)(rx[n - 2] | (rx[n - 1] << 8));
  if (!okFrame) {
    failures++;
    return false;
  }
  for (int i = 0; i < count; i++) out[i] = (uint16_t)(rx[3 + 2 * i] << 8 | rx[4 + 2 * i]);
  delay(10);  // a short gap before the next request (Modbus needs >= 3.5 characters)
  return true;
}

uint32_t errors() { return failures; }
}  // namespace modbus
