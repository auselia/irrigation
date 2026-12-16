// The 8 relays sit behind a TCA9554 I/O expander (I2C 0x20 on SDA 42 / SCL 41), not on GPIOs.
// The expander keeps its outputs through an ESP32 reset, so begin() must run first thing in
// setup(): a pump that was on when the ESP crashed stays on until this writes it off.
#pragma once
#include <cstdint>

namespace relays {
bool begin();                  // all off, then pins as outputs. false = expander not answering
bool set(int channel);         // 0 = all off, else exactly that one channel (1..8) on
bool verify();                 // read back and re-assert; false = I2C failure
uint8_t state();               // bit 0 = CH1
bool ok();
}  // namespace relays
