# Controller board: Waveshare ESP32-S3-(POE-)ETH-8DI-8RO

Confirmed 2026-12-16 from Waveshare's documentation (https://docs.waveshare.com/ESP32-S3-ETH-8DI-8RO,
which covers both the plain and the PoE version) and ESPHome's device page
(https://devices.esphome.io/devices/waveshare-esp32-s3-eth-8di-8ro/), which agree. Still check against
the real board (relay clicks, Ethernet link) in phase 0.

Module: ESP32-S3-WROOM-1U-N16R8 (16 MB flash, 8 MB octal PSRAM). Power 7-36 V or 5 V USB-C.

| Function | Pins |
|---|---|
| Relays CH1-CH8 | TCA9554 I/O expander at I2C 0x20, pins EXIO1-EXIO8 (0-7); high = on in ESPHome's config |
| I2C (expander + RTC) | SDA GPIO42, SCL GPIO41 |
| RTC | PCF85063, interrupt GPIO40 |
| Digital inputs DI1-DI8 | GPIO4-GPIO11 (opto-isolated; pull-up, active low) |
| Ethernet W5500 (SPI) | MOSI 13, MISO 14, SCLK 15, CS 16, INT 12, RST 39 |
| RS485 (UART1) | TX GPIO17, RX GPIO18. No direction pin listed: direction is automatic |
| microSD | D0 GPIO45, CMD GPIO47, SCK GPIO48 (1-bit) |
| RGB LED | GPIO38 (WS2812) |
| Buzzer | GPIO46 |
| BOOT button | GPIO0 |
| Scales (analog) | GPIO1 = jug (Matthias's P1), GPIO2 = P2 control, GPIO3 = P3 Hope (ADC, 12 bit, 11 dB) |
| Free | GPIO21 |

Notes for the firmware:
- Relays go through the expander, so "all relays off at boot" means writing the expander to 0 as early
  as possible, and an I2C failure must be treated as a fault (the relay state is then unknown).
- GPIO45 and GPIO46 are strapping pins.
- ESPHome cannot run Ethernet and Wi-Fi together; Ethernet only is the plan anyway.
