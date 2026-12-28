# Controller firmware

The ESP32-S3 firmware of the irrigation rig. It reads the scales and sensors, waters the plants on its own and sends the data to the lab PC over MQTT and straight to the website over Wi-Fi ([docs/CONTRACT.md](../docs/CONTRACT.md)).

- `make fw-test`: run the tests of the watering logic on this computer.
- `make fw-build`: build. Copy `include/secrets.example.h` to `include/secrets.h` first and fill in the passwords and keys.
- `make fw-flash`: build and flash over USB.
- `make fw-monitor`: open the serial console. Keys 1-8 test a pump for 30 s, and `help` lists the commands.

In: `include/site_config.h` (the lab settings), `include/secrets.h` (the passwords and keys). The pins are in `include/board.h`, and the safety rules are in `lib/rig/controller.h`.

Traps:
- One ADC step is 27-36 g with the present scales. Use a tolerance of 20-30 g, not 5 g.
- `JUG_LEVEL_CHECK` is 0. Nothing stops a pump that empties the jug. The jug calibration is only in the board's flash (`cal jug`).
- Opening the USB serial port restarts the board.
- The first build downloads about 1 GB of tools.
