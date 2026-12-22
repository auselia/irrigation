// The serial console for bench work: scale readings, calibration and a pump test.
// Author: Nicolás Villegas Castillo - Universidad de los Andes, after Matthias Ruhe's Motores.cpp
#pragma once
#include <cstdint>

namespace console {

void poll(uint64_t now);  // reads typed commands, and prints the scales while "watch" is on
// The relay channel of a running pump test, or 0. The test stops when its time ends or a watering starts.
int pumpTest(uint64_t now);
void stopPumpTest(const char* why);

}  // namespace console
