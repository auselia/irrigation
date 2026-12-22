# Auselia irrigation rig

Gravimetric irrigation and sensing for potted blueberries, plus the website at admin.auselia.com.

| Folder | What |
|---|---|
| `docs/` | [The build brief](docs/brief.md) and [the data contract](docs/CONTRACT.md): read the contract before changing any side |
| `config/` | `columns.json`: the CSV columns, shared by the website and the bridge |
| `firmware/` | ESP32-S3 controller (PlatformIO). Lab settings in `firmware/include/site_config.h`. [README](firmware/README.md) |
| `tools/` | `fake_controller.py` (stand-in for the ESP32, for testing); later the bench scripts: Modbus scan, set address, calibrate scale, pump flow |
| `server/` | Lab PC: Mosquitto + bridge (CSV, SQLite, sync to the website). [Setup guide](server/README.md) |
| `web/` | admin.auselia.com (Next.js + Supabase) |
| `data/` | CSV output on the lab PC, never committed |

Run `make help` for the commands.

This repository is public. Never commit keys, passwords or research data.
