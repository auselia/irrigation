# Auselia irrigation: build brief for Claude Code

Automatic irrigation and sensing for potted blueberries in a research setting. Water is dosed by weight (gravimetric), the plants are logged continuously, and the data has to line up in time with a separate acoustic emission (AE) acquisition system.

This brief covers the minimum system (step 0) that was ordered, plus the later steps the code should be ready for.

Treat anything marked **VERIFY** as unconfirmed. Check it against the datasheet, the manual or the real device before relying on it.

---

## 1. The experiment

| Group | Plants | Water supply | Measured |
|---|---|---|---|
| Weighed Emeralds | 2 now (1 control, 1 drought); 5 later (2 control, 3 drought) | One peristaltic pump each | Weight, soil moisture/temp/EC |
| Other Emeralds | 5, in 5 L pots | One shared peristaltic pump (manifold) | Nothing (timer only) |
| 40 L pots | 5 | Existing 12 V diaphragm pump | Nothing (timer only) |

- The 5 weighed plants (once step 5 is built) also carry the AE sensors. The AE acquisition is a separate system, so both must use the same NTP time source.
- **Water source:** a 20 L jug. In step 1 the jug goes on its own scale for water level, a low-water alarm and litres used.
- **Air:** one temperature and humidity sensor at canopy height.

---

## 2. Parts (step 0, ordered)

| Part | Key facts for the code |
|---|---|
| **Waveshare ESP32-S3-POE-ETH-8DI-8RO** (without PoE) | ESP32-S3, W5500 Ethernet (SPI), 8 relays, 8 opto-isolated digital inputs, isolated RS485 with a 120 Ω termination jumper, RTC, 7–36 V input. **VERIFY** all pin assignments and how the relays are driven (GPIO or I/O expander) from the Waveshare wiki and schematic; don't guess pins. In ESPHome, Ethernet and WiFi can't run at the same time, and microSD support is uncertain. |
| 12 V 3 A power adapter | Powers everything. Pumps run one at a time (3 A budget). |
| Peristaltic pump ×3, 12 V | P1 (control plant), P2 (drought plant), EM (other Emeralds manifold). Self-priming, can't siphon when off. Flow rate (ml/s) must be measured. |
| Existing 12 V diaphragm pump | Feeds the 40 L pots. Switched by a board relay. |
| Bathroom scale ×2 | Glass scales with 4 half-bridge load cells each, combined into one full bridge per scale. |
| **Load cell module, round board** (RS485 · 3 PCS) | RS485 Modbus RTU, one per scale; the third is for the jug in step 1. **VERIFY:** supply range, register map and calibration procedure. The listing doesn't publish them; ask the seller for the manual. Bare board, so it needs a small box. |
| USB to RS485 adapter (CH340) | For setting addresses and calibrating from a PC, and for sniffing the bus. |
| XY-MD02 air sensor (SHT-type) | RS485 Modbus RTU. **VERIFY** registers: input registers 0x0001 temp (×0.1 °C), 0x0002 RH (×0.1 %) via function 04; holding 0x0101 address, 0x0102 baud. |
| ComWinTop THC-S soil probe ×2 | RS485 Modbus RTU, moisture, temperature and EC. **Ships at 4800 baud, address 1.** **VERIFY** registers: holding 0x0000 moisture (×0.1 %), 0x0001 temp (×0.1 °C, signed), 0x0002 EC (µS/cm); 0x07D0 address, 0x07D1 baud. |
| 4-core shielded cable 22 AWG, 10 m | Bus cable: +12 V, GND, A, B. Shield to GND at the controller end only. |
| Cat6 3 m | Controller to the lab network or PC. |
| F15 lever connectors, ferrules, red/black wire | Wiring only. |
| Drip kit, grow light | Plumbing and light. The grow light runs on mains; put it on a plug timer, not through the board. |

### Bus and wiring

- **Bus settings:** one RS485 bus at **9600 8N1** for every device.
- **Addresses:** every device ships at address 1, so each one must be set **alone** with the USB adapter before it joins the bus.
- **Power:** every device gets +12 V from the supply directly (star wiring), and nothing draws power through another device.
- **Termination:** at the controller end, using the board jumper. Add 120 Ω at the far end only if the runs get long.

**Address plan**

| Address | Device |
|---|---|
| 1, 2 | Scales P1, P2 |
| 3 | Jug scale (step 1) |
| 4–6 | Scales P3–P5 (step 5) |
| 10 | Air sensor |
| 21, 22 | Soil probes P1, P2 (23–25 in step 5) |

**Relay plan.** Each relay's COM gets +12 V, NO goes to pump +, and pump − goes to GND.

| Relay | Load |
|---|---|
| CH1 | P1 |
| CH2 | P2 |
| CH3 | EM manifold |
| CH4 | 40 L diaphragm pump |
| CH5–CH7 | P3–P5 (step 5) |
| CH8 | Spare |

---

## 3. Architecture (proposed)

```
[scales, soil, air] --RS485 Modbus--> [ESP32-S3 controller] --relays--> [pumps]
                                            |
                                         Ethernet (MQTT)
                                            |
                         [lab PC: Mosquitto + logger + dashboard]
```

- **The controller decides on its own.** Watering logic, safety limits and the last known setpoints live on the ESP32, so a dead PC never stops or floods the plants.
- **The PC records and displays.** It handles logging, the dashboard, changing setpoints and data export.
- **Firmware:** ESPHome over Ethernet (W5500), using `modbus_controller` for the bus and MQTT to the PC.
  - Fall back to PlatformIO + Arduino/ESP-IDF if ESPHome gets in the way, for example with the load cell module's registers or the dosing state machine.
  - Decide this in phase 2, after reading the load cell manual.
- **PC side:** Mosquitto, plus a Python service that subscribes to MQTT and writes:
  - daily CSV files (the research data of record)
  - SQLite (for the dashboard)
  - a small web dashboard (FastAPI/Streamlit, or Grafana on SQLite)
- **Time:** RTC on the board, synced to NTP from the same server the AE system uses. Every record carries a UTC timestamp.

### Repo layout

```
auselia/
  firmware/        ESPHome YAML (or PlatformIO project)
  tools/           modbus_scan.py, set_address.py, calibrate_scale.py, pump_flow.py
  server/          logger, dashboard, docker-compose (mosquitto)
  config/          devices.yaml (addresses, registers), plants.yaml (targets, calibration)
  data/            CSV output (gitignored)
  docs/            wiring, calibration records, this brief
```

---

## 4. Control logic

### Weighing

- Read raw or gross counts from each module. **Keep zero and span calibration in config, not in the module's tare**, so a module reboot can't shift the zero or produce negative readings.
- Average about 10 readings per sample, use a median filter for outliers, and record raw and filtered values.
- Flag readings as stable or unstable (for example when someone touches the pot).

### Gravimetric watering (P1, P2, later P3–P5)

**Settings per plant**
- `target_g`: weight at the treatment's water level. For control, this is container capacity, measured after saturating and draining. For drought, it's a lower setpoint, or a fraction of what the control plant uses.
- `trigger_deficit_g`: water when the weight drops this far below target.
- `max_dose_ml`, `max_daily_ml`, `pump_ml_per_s` (calibrated).

**Watering cycle** (runs on a schedule, e.g. at fixed hours, or when weight < target − deficit):
1. Pulse the pump for a short time, capped by `max_dose_ml`.
2. Wait for the weight to settle (about 60 s, tune this).
3. Re-weigh, and repeat until the weight is within tolerance of target or the dose cap is reached.

**Logged per watering:** start, end, pump seconds, weight before and after, water delivered (from the weight change).
**Daily water use:** weight lost between waterings. This is the transpiration estimate.

### Timer groups (EM manifold, 40 L)

Water by time of day and duration (ml from calibrated flow). Settable over MQTT.

### Safety (enforced in firmware, not the PC)

- **Pumps:** all relays off at boot and on any fault. Only one pump on at a time. Hard maximum on-time per pulse.
- **Stale data:** no watering on stale data. If Modbus has gone silent for more than N seconds, that plant is locked out.
- **No weight gain:** if the weight doesn't rise while pumping, stop, alarm, and lock out. The cause is an empty jug, a clog or a disconnected tube.
- **Daily volume cap** per plant.
- **Jug low-water lockout** (step 1).
- **Watchdog**, and a heartbeat over MQTT.

---

## 5. Data to log

- **Every 60 s:**
  - Each scale: raw and filtered weight.
  - Each soil probe: moisture, temperature and EC.
  - Air sensor: temperature and RH, plus VPD calculated from them.
  - Relay states.
  - Device online/offline.
- **Events:** watering start/stop with weights and doses, alarms, setpoint changes, reboots, calibration changes.
- **Files:** one CSV per day with a fixed header. Units go in the column names (`p1_weight_g`, `air_t_c`, etc.), timestamps in ISO-8601 UTC.

---

## 6. Build plan

**Phase 0: bench bring-up**
- Flash the controller.
- Bring up Ethernet and NTP sync.
- Click each relay from the dashboard or MQTT.
- RS485 loopback with the USB adapter.
- *Done when:* each relay switches on command, and the board answers Modbus frames sent from the PC.

**Phase 1: device setup**
- `tools/` scripts (pymodbus or minimalmodbus): scan, read registers, set address and baud.
- Set every device to its planned address and 9600 baud, one at a time.
- *Done when:* every device answers on the shared bus at its own address.

**Phase 2: scales**
- Get the round board's manual.
- Wire the 4 half-bridges into a full bridge.
- Calibrate with known masses (zero, plus 2–3 points up to about 10 kg).
- Run a 24–48 h drift test with a constant load.
- *Done when:* repeatability and drift are recorded in `docs/`, and you know the noise level in grams.

**Phase 3: firmware core**
- Modbus polling, sensor publishing, relay control with the safety rules, config in flash, MQTT topics.
- *Done when:* pulling a sensor cable or killing the PC can never leave a pump running.

**Phase 4: PC platform**
- Mosquitto, the logger (CSV + SQLite) and the dashboard: live values, weight charts, watering log, setpoints.
- *Done when:* 48 h of unattended logging with no gaps.

**Phase 5: pumps and dry run**
- Measure each pump's flow (ml/s) by weight.
- Run the gravimetric loop into a container on a scale, with no plant.
- *Done when:* a dose of X ml lands within ±5 % of X.

**Phase 6: live**
- Two plants.
- Saturate and drain to set `target_g`.
- Start control and drought.
- Check daily water use against hand weighings for a week.

**Later steps** (the code should already allow for them)
- Step 1: jug scale at address 3, with low-water alarm and litres used.
- Step 3: 7" touchscreen.
- Step 4: UPS.
- Step 5: three more weighed plants (addresses 4–6 and 23–25, relays CH5–CH7).

---

## 7. Open items to settle first

1. Round load cell board: register map, supply voltage, and whether it gives raw counts or only tared weight.
2. Exact GPIO and relay-driver details of the Waveshare board (wiki and schematic).
3. Drought treatment definition: a fixed weight setpoint, or a percentage of control water use?
4. Watering schedule: fixed hours, or on deficit?
5. Sample rate and file format the AE side wants to merge with.
