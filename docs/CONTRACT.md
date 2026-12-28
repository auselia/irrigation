# Data contract

The single source of truth for how the controller, the lab PC bridge and the website talk.
Change this file first, then the code on each side. Version: **1** (2026-11-29).

```
controller (ESP32) --MQTT--> bridge (lab PC) --HTTPS--> Supabase <-- admin.auselia.com
                   <--MQTT--                 <--HTTPS--
```

Ground rules

- **The controller is in charge of the plants.** It waters from its own copy of the settings and
  enforces every safety limit itself. Nothing upstream can switch a pump directly; the most the
  website can do is change settings or ask for one capped dose, and the controller may refuse.
- **The lab PC CSV files are the data of record.** Supabase is a mirror for the website. If the
  internet is down, the bridge keeps writing CSVs and buffers uploads in SQLite until it is back.
- **Time is UTC everywhere**, ISO-8601 with `Z` (`2026-11-29T14:03:00Z`). The controller's clock
  comes from NTP (same server as the AE system) and the board RTC.
- **Units live in names** (`weight_g`, `t_c`, `ec_us_cm`), never in values.
- Plant ids are `p1`..`p5`, timer groups are `em` (Emerald manifold) and `l40` (40 L pots), the jug
  is `jug`. New hardware is a new entry in `config/`, not a new field shape.

---

## 1. MQTT (controller ↔ bridge)

Broker: Mosquitto on the lab PC, LAN only, username/password, no anonymous access.
Topic prefix: `auselia/rig1/`. Payloads are JSON. QoS 1 for everything, telemetry included: the bridge
keeps a persistent session (`clean_session=false`, fixed client id), so the broker holds readings
while the bridge restarts and none are missing from the CSV of record.

| Topic | Direction | Retained | When |
|---|---|---|---|
| `status` | controller → | yes | on connect, every 30 s, and as Last Will (`{"online":false}`) |
| `telemetry` | controller → | no | every 60 s, aligned to the minute |
| `event` | controller → | no | on every event (watering, alarm, boot, ...) |
| `config/desired` | bridge → | yes | whenever the settings change |
| `config/applied` | controller → | yes | after validating a new `config/desired` |
| `cmd` | bridge → | no | one-off commands (dose now, reset an alarm) |
| `cmd/result` | controller → | no | outcome of each `cmd` |

### 1.1 `status`

```json
{
  "online": true,
  "ts": "2026-11-29T14:03:12Z",
  "fw": "0.1.0",
  "uptime_s": 86400,
  "boot_id": "7f3a91c2",          // random per boot, 8 hex chars
  "ntp_synced": true,
  "ip": "192.168.1.50",
  "config_version": 12,           // last applied settings version
  "free_heap": 182000,
  "modbus_errors_1h": 0
}
```

The website shows the controller as offline when the last `status` is older than 90 s.

### 1.2 `telemetry` (every 60 s)

```json
{
  "ts": "2026-11-29T14:03:00Z",
  "scales": {
    "p1": { "raw": 812345, "weight_g": 2140.3, "stable": true, "ok": true },
    "p2": { "raw": 790112, "weight_g": 1987.0, "stable": false, "ok": true }
  },
  "soil": {
    "p1": { "moisture_pct": 31.2, "t_c": 18.4, "ec_us_cm": 410, "ok": true }
  },
  "air": { "t_c": 21.5, "rh_pct": 63.1, "ok": true },
  "relays": { "p1": false, "p2": false, "em": false, "l40": false },
  "lockouts": ["p2"]
}
```

- `weight_g` is a trimmed mean of the last 10 one-second reads (each itself an average of 64 ADC
  samples), computed with the calibration (never a module's own tare). `raw` is what it came
  from, in **ADC millivolts** for the analog scales in use today, so weights can be recalculated
  after a recalibration: `weight_g = (raw - zero_raw) * g_per_count`.
- `stable` is true when the filtered window spans at most a set number of grams
  (`SCALE_STABLE_BAND_G` in the firmware's site config).
- `ok: false` means the device did not answer this cycle; its values are then `null`.
- Devices that are not installed yet are simply absent.
- VPD is **not** sent; the bridge and website compute it from `air.t_c` and `air.rh_pct`.

### 1.3 `event`

```json
{ "ts": "2026-11-29T14:00:41Z", "boot_id": "7f3a", "seq": 1042, "kind": "watering_end",
  "target": "p1", "data": { ... } }
```

`boot_id` + `seq` (increments per event, restarts at boot) identifies an event uniquely and makes
uploads idempotent.

| `kind` | `target` | `data` |
|---|---|---|
| `boot` | — | `{ "fw": "0.1.0", "reset_reason": "power_on" }` |
| `watering_start` | plant or group | `{ "reason": "schedule" \| "deficit" \| "manual", "weight_before_g": 2010.2 }` |
| `watering_end` | plant or group | `{ "pump_s": 14.2, "pulses": 3, "weight_before_g": 2010.2, "weight_after_g": 2138.9, "delivered_g": 128.7, "stop": "target_reached" \| "dose_done" \| "dose_cap" \| "daily_cap" \| "no_gain" \| "stale_data" \| "fault" \| "aborted" }` (timer groups: `"done"`) |
| `alarm` | plant, group or `system` | `{ "code": "...", "message": "..." }` |
| `alarm_clear` | same | `{ "code": "..." }` |
| `config_applied` | — | `{ "version": 12 }` |
| `config_rejected` | — | `{ "version": 13, "errors": ["p1.max_dose_ml > hard limit 300"] }` |

Timer groups (`em`, `l40`) have no scale, so their `watering_end` carries `pump_s` and
`delivered_ml_est` (from the calibrated flow) instead of weights.

Alarm codes: `stale_data`, `no_weight_gain`, `daily_cap`, `jug_low`, `relay_fault`,
`pump_overrun`, `unstable_scale`. (`relay_fault`: the relay expander stopped answering, all
pumping is blocked until it does.)

`dose_done`: a manual dose delivered what was asked. `aborted`: new settings arrived mid-watering. A plant with an active `stale_data`,
`no_weight_gain` or `pump_overrun` alarm is **locked out** until the alarm clears (`stale_data`)
or someone resets it (the other two).

### 1.4 `config/desired` and `config/applied`

The whole settings document, every time (no partial patches), with a version that only goes up:

```json
{
  "version": 13,
  "plants": {
    "p1": { "enabled": true, "treatment": "control", "target_g": 2150, "trigger_deficit_g": 40,
            "tolerance_g": 5, "max_dose_ml": 150, "max_daily_ml": 800,
            "pump_ml_per_s": 1.85, "schedule": ["06:00", "14:00"], "on_deficit": true,
            "scale": { "zero_raw": 512000, "g_per_count": 0.00731 } }
  },
  "timers": {
    "em":  { "enabled": true, "times": ["07:00", "15:00"], "duration_s": 60, "pump_ml_per_s": 2.1 },
    "l40": { "enabled": false, "times": [], "duration_s": 0 }
  },
  "safety": { "settle_s": 60, "max_pulse_s": 30, "stale_after_s": 180, "jug_low_g": 2000 }
}
```

`schedule` and `times` are **local time (America/Santiago)**, since that is how people think about
watering; everything logged is UTC.

The controller checks the document against its **compiled-in hard limits** (these protect the
plants even from a bad website or a typo) and either applies all of it or none of it:

| Setting | Hard limit in firmware |
|---|---|
| `max_dose_ml` | 1–300 |
| `max_daily_ml` | 0–2000 |
| `max_pulse_s` | 1–60 |
| `duration_s` (timers) | 0–600 |
| `target_g` | 100–30000 |

Scale calibration, in order of precedence: `plants.*.scale` here if present, then the values set
on the controller's serial console (`cal p1 zero`, `cal p1 span 5000`), then the firmware's site
config.

`plants.*.timer_s` (0-600, optional): while a plant's `target_g` is `null`, each of its
`schedule` times runs its pump for this many seconds (fixed-time mode, like a timer group). Its
`watering_start`/`watering_end` carry `"mode": "timer"`. A stale scale doesn't block it; a low jug,
a relay fault or `pump_overrun` does.

Otherwise, a plant whose `target_g` or `pump_ml_per_s` is `null` is never watered (not measured yet), and
neither is one with `"enabled": false`.

It then publishes `config/applied` (`{ "version": 13, "ok": true }` or
`{ "version": 13, "ok": false, "errors": [...] }`) and keeps running the last good version on
rejection. Settings are stored in flash, so a reboot with no PC keeps watering.

### 1.5 `cmd` and `cmd/result`

```json
{ "id": 551, "kind": "dose", "target": "p1", "ml": 50, "issued_at": "2026-11-29T14:05:00Z" }
{ "id": 552, "kind": "reset_alarm", "target": "p2", "code": "no_weight_gain", "issued_at": "..." }
```

`cmd/result` is sent when the controller accepts or refuses the command, not when the watering
ends (that is the `watering_end` event): a dose with several pulses takes longer than the 120 s the
website waits for a result.

The controller ignores any `cmd` whose `issued_at` is more than 120 s old (so a PC that was
offline never doses late), and every dose still obeys `max_dose_ml`, the daily cap and the
lockouts. Result: `{ "id": 551, "ok": true }` or `{ "id": 551, "ok": false, "error": "locked_out" }`.

---

## 2. CSV files (lab PC, data of record)

`data/YYYY-MM-DD.csv` (UTC day), one row per `telemetry` message, fixed header from day one with
columns for every *planned* channel (empty until the hardware exists), so files never change shape:

```
ts_utc,
p1_raw,p1_weight_g,p1_stable,p1_soil_moisture_pct,p1_soil_t_c,p1_soil_ec_us_cm,
  (same six for p2, p3, p4, p5)
jug_raw,jug_weight_g,air_t_c,air_rh_pct,air_vpd_kpa,
relay_p1,relay_p2,relay_p3,relay_p4,relay_p5,relay_em,relay_l40,lockouts
```

`lockouts` is the plant ids joined with `;` (e.g. `p2;p3`). Booleans are `true`/`false`, missing
values are empty. The exact list lives in `web/src/lib/columns.ts`; the bridge must use the same
order. The bridge uploads each row to Supabase as `{ "ts": ..., "data": { column: value } }`
without `ts_utc`.

`data/events-YYYY-MM.csv`: `ts_utc,boot_id,seq,kind,target,data_json`.

The website's CSV export produces exactly these columns.

---

## 3. Bridge ↔ Supabase

One Edge Function, `bridge-sync`, called by the bridge every 10 s. Auth: `apikey` = project
publishable key, `x-bridge-key` = the rig's own secret (stored hashed). Body ≤ 1 MB.

Request:

```json
{
  "status":   { ...latest MQTT status... },
  "samples":  [ { "ts": "...", "data": { "p1_weight_g": 2140.3, ... } } ],   // flattened CSV row, up to 500
  "events":   [ { "boot_id": "7f3a", "seq": 1042, "ts": "...", "kind": "...", "target": "p1", "data": {} } ], // up to 500
  "applied":  { "version": 13, "ok": true, "errors": [] },
  "results":  [ { "id": 551, "ok": true } ]
}
```

Response:

```json
{ "ok": true, "config": { ...desired document, only if its version > applied... },
  "commands": [ { "id": 553, "kind": "dose", ... } ] }
```

Uploads are idempotent (samples keyed by `ts`, events by `boot_id`+`seq`), so the bridge simply
re-sends whatever it has not had acknowledged. After an outage it backfills from SQLite, oldest
first, 500 at a time.

**Wi-Fi uplink.** The controller also calls `bridge-sync` itself, over the campus Wi-Fi, once a
minute, with its own key (`bridge_keys.kind = 'controller'`). It sends the same samples (rows
made like the bridge's, `firmware/lib/rig/sample_row.cpp`), events, status, applied version and
command results, and keeps up to about 24 h unsent in PSRAM. So the website keeps its data when
the lab PC is off. The PC's CSV files still miss those hours. Its calls set `direct_seen_at`,
not `bridge_seen_at`. With two callers, the function keeps the newest status (by `ts`) and the
highest applied version. Settings and commands can come back to either caller: each command
goes to one caller only, and the controller applies a settings version only if it is newer than
the one it runs.

## 4. Supabase tables (summary)

| Table | Written by | Notes |
|---|---|---|
| `samples (ts pk, data jsonb)` | bridge, controller (Wi-Fi) | one row per minute, ~525k/year |
| `events (boot_id, seq, ts, kind, target, data)` | bridge, controller (Wi-Fi) | |
| `controller_status` (one row) | bridge, controller (Wi-Fi) | latest `status` + `applied`, `bridge_seen_at`, `direct_seen_at` |
| `config_versions (version, config, created_by, note)` | website | latest row = desired settings |
| `commands (id, kind, payload, status, created_by, ...)` | website, then bridge | pending → sent → done / failed / expired |
| `people (email, role)` | admin | allowlist: `admin`, `operator`, `viewer` |

Website checks mirror the firmware hard limits so people get the error on the form, but the
firmware's check is the one that counts.
