# Controller firmware (ESP32-S3)

Runs on the Waveshare ESP32-S3-POE-ETH-8DI-8RO ([pins](../docs/hardware.md)). It reads the scales and
the RS485 sensors, waters the plants on its own and talks to the lab PC's broker over Ethernet
([messages](../docs/CONTRACT.md)). The lab PC forwards everything to admin.auselia.com.

| Where | What |
|---|---|
| `lib/rig/` | The watering and safety logic, plain C++ with no hardware: tested on a computer |
| `test/test_rig/` | Those tests: `pio test -e native` |
| `src/` | Hardware: relays (TCA9554), Modbus, analog scales, RTC, Ethernet + MQTT + NTP, main loop |
| `include/site_config.example.h` | Lab-specific values to copy into `site_config.h` (git-ignored) |

## What it guarantees

- **All relays off at boot**, before anything else (the relay expander keeps its state through an
  ESP32 reset), and never two on at once.
- Weighed plants are watered in pulses of at most `max_pulse_s`, re-weighed after `settle_s`,
  never more than `max_dose_ml` per watering or `max_daily_ml` per day (the daily total survives a
  reboot).
- **No weight gain while pumping** (empty jug, clog, loose tube) stops the pump and locks the plant
  until someone resets the alarm on the website. The lock survives a reboot.
- No watering on stale or unstable scale data, below the jug's low level, or while the relay
  expander doesn't answer.
- A plant without a measured `target_g` and `pump_ml_per_s` is never watered.
- Settings outside the compiled-in hard limits are rejected whole; the last good ones stay.
- It keeps watering with the settings stored in flash when the network or the lab PC is down.
  Readings are queued in RAM (about 3 hours) while the broker is unreachable.
- Remote doses older than 2 minutes, or arriving before the clock is set, are refused.
- A watchdog restarts the board if the main loop hangs for 15 s.

## Setup and flashing

1. Install PlatformIO (`pipx install platformio`, or the VS Code extension).
2. `cp include/site_config.example.h include/site_config.h` and fill in the lab PC's IP, the
   `controller` MQTT password from `server/mosquitto/passwd`, and the NTP server the AE system uses.
   Check the scale calibration and which soil probe address belongs to which pot.
3. Plug the board in over USB-C, then:

   ```bash
   cd firmware
   pio run -e controller -t upload
   pio device monitor -e controller
   ```

The first build downloads about 1 GB of toolchain.

## Bench checklist (before any plant is connected)

1. With the pumps disconnected, power on: the log says `relays off` and all relay LEDs are dark.
2. Type `raw` in the serial monitor: each scale's millivolts and grams, Ethernet, MQTT and NTP state.
3. **Calibrate each scale** with its empty pot holder and a known mass:
   `cal p1 zero` (empty), then put e.g. 5000 g on it and `cal p1 span 5000`. Values are saved in flash.
4. On the website, enter each plant's settings (target weight and pump flow stay empty until
   measured: no watering happens before that). The log shows `config_applied`.
5. Disconnect a scale's cable: within `stale_after_s` the website shows a `stale_data` alarm.
6. Run a dose into a container on the scale with a disconnected tube: it must stop with
   `no_weight_gain`.

## Scale resolution: measure before trusting the 5 g tolerance

The scales come into the ESP32's own 12-bit ADC. At 11 dB attenuation one step is about 0.8 mV,
and with the bench calibration (28-37 mV/kg) **1 mV is 27-36 g**. The firmware averages 64 samples
per read and 10 reads per weight, which helps, but the ESP32 ADC also drifts with temperature.

So the brief's default `tolerance_g: 5` is probably not reachable. Run the phase 2 drift test with
`raw` logged (or from the CSV's `pX_raw` column) for 24-48 h with a constant load, then set the
tolerance and `SCALE_STABLE_BAND_G` from the noise you see. If the noise is well above ~10 g, an
external 16- or 24-bit ADC (ADS1115/ADS1220 on I2C/SPI, or HX711 on the bridges) would fix it.
The firmware only needs a new reading source for that.

## Not yet verified on the real board

Everything here was built and the logic tested on a computer, but not run on the hardware:
Ethernet/MQTT, the RTC driver, the air sensor's registers (XY-MD02, marked VERIFY) and the soil
probe to pot mapping. Follow the bench checklist first.
