# Auselia irrigation rig

Gravimetric irrigation and sensing for potted blueberries, plus the website at admin.auselia.com.

| Folder | What |
|---|---|
| `docs/` | [The build brief](docs/brief.md) and [the data contract](docs/CONTRACT.md): read the contract before changing any side |
| `config/` | Bus addresses, registers, relays, starting plant settings |
| `firmware/` | ESP32-S3 controller (ESPHome or PlatformIO, decided in phase 2) |
| `tools/` | Bench scripts: Modbus scan, set address, calibrate scale, pump flow |
| `server/` | Lab PC: Mosquitto + bridge (CSV, SQLite, sync to Supabase) |
| `web/` | admin.auselia.com (Next.js + Supabase) |
| `data/` | CSV output on the lab PC, never committed |

This repository is public. Never commit keys, passwords or research data.
