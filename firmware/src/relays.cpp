// Drives the 8 relays through the TCA9554 I/O expander. See relays.h.
// Author: Nicolás Villegas Castillo - Universidad de los Andes, after Matthias Ruhe's Motores.cpp
#include "relays.h"

#include <Arduino.h>
#include <Wire.h>

#include "board.h"

namespace relays {
namespace {
constexpr uint8_t kAddr = board::kRelayExpanderAddr, kOutput = 0x01, kConfig = 0x03;
uint8_t want = 0;
bool good = false;

bool write(uint8_t reg, uint8_t v) {
  Wire.beginTransmission(kAddr);
  Wire.write(reg);
  Wire.write(v);
  return Wire.endTransmission() == 0;
}
bool read(uint8_t reg, uint8_t& v) {
  Wire.beginTransmission(kAddr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(kAddr, (uint8_t)1) != 1) return false;
  v = Wire.read();
  return true;
}
}  // namespace

bool begin() {
  want = 0;
  // Output register first (all low = off), then make the pins outputs, so no relay ever
  // flickers on during start-up.
  good = write(kOutput, 0x00) && write(kConfig, 0x00);
  return good;
}

bool set(int channel) {
  uint8_t v = (channel >= 1 && channel <= 8) ? (uint8_t)(1u << (channel - 1)) : 0;
  if (v == want && good) return true;
  // Turning one on: everything else off in the same write, so two can never be on together.
  want = v;
  good = write(kOutput, v);
  return good;
}

bool verify() {
  uint8_t out = 0, cfg = 0xFF;
  bool okRead = read(kOutput, out) && read(kConfig, cfg);
  if (!okRead || out != want || cfg != 0x00) {
    // Expander reset (brown-out) or a glitch: re-assert the wanted state.
    good = write(kOutput, want) && write(kConfig, 0x00);
    if (good) good = read(kOutput, out) && out == want;
  } else {
    good = true;
  }
  return good;
}

uint8_t state() { return want; }
bool ok() { return good; }
}  // namespace relays
