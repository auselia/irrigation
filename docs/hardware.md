# Controller board: Waveshare ESP32-S3-POE-ETH-8DI-8RO

The pin map is in `firmware/include/board.h`. The site wiring (scales, relays, sensor addresses) is in
`firmware/include/site_config.example.h`.

- Module: ESP32-S3-WROOM-1U-N16R8 (16 MB flash, 8 MB octal PSRAM). It needs an external Wi-Fi antenna on its U.FL connector.
- Power: 7-36 V on the screw terminal, or 5 V on USB-C.
- The relays go through an I2C expander. The firmware writes them off before it does anything else at boot. An I2C failure is a fault, because the relay state is then unknown.
- Sources: https://docs.waveshare.com/ESP32-S3-ETH-8DI-8RO and https://devices.esphome.io/devices/waveshare-esp32-s3-eth-8di-8ro/.
