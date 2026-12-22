// Drives the 8 relays through the TCA9554 I/O expander (address in board.h).
// Author: Nicolás Villegas Castillo - Universidad de los Andes, after Matthias Ruhe's Motores.cpp
#pragma once
#include <cstdint>

// The expander keeps its outputs through an ESP32 reset. Call begin() first in setup(), because a pump
// that was on when the ESP32 stopped stays on until begin() turns it off.
namespace relays {
bool begin();                  // all off, then pins as outputs. false = expander not answering
bool set(int channel);         // 0 = all off, else exactly that one channel (1..8) on
bool verify();                 // reads back and writes again if wrong. false = I2C failure
uint8_t state();               // bit 0 = CH1
bool ok();
}  // namespace relays
