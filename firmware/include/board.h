// Pin and bus addresses of the Waveshare ESP32-S3-POE-ETH-8DI-8RO. The one place these values live.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
// Source: https://docs.waveshare.com/ESP32-S3-ETH-8DI-8RO (same pins on the PoE version).
#pragma once

namespace board {
// I2C bus, shared by the relay expander and the real-time clock.
constexpr int kI2cSda = 42;
constexpr int kI2cScl = 41;
constexpr int kI2cHz = 100000;
constexpr int kRelayExpanderAddr = 0x20;  // TCA9554, pins EXIO1-EXIO8 drive relays CH1-CH8
constexpr int kRtcAddr = 0x51;            // PCF85063
constexpr int kRtcInt = 40;

// RS485 port (UART1). The board switches the bus direction itself.
constexpr int kRs485Tx = 17;
constexpr int kRs485Rx = 18;

// Ethernet chip (W5500) on SPI.
constexpr int kEthMosi = 13;
constexpr int kEthMiso = 14;
constexpr int kEthSclk = 15;
constexpr int kEthCs = 16;
constexpr int kEthInt = 12;
constexpr int kEthRst = 39;

// Not used by the firmware yet.
constexpr int kDigitalIn[8] = {4, 5, 6, 7, 8, 9, 10, 11};  // DI1-DI8, opto-isolated, active low
constexpr int kSdD0 = 45, kSdCmd = 47, kSdClk = 48;         // microSD, 1-bit mode
constexpr int kRgbLed = 38;                                  // WS2812
constexpr int kBuzzer = 46;
constexpr int kBootButton = 0;
// GPIO1-GPIO3 (ADC) and GPIO21 are free on the header. The scales use GPIO1-GPIO3 (site_config.h).
// GPIO0, GPIO45 and GPIO46 are strapping pins.
}  // namespace board
