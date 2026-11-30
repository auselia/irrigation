# Lab PC: broker and bridge

Two services, both in Docker:

- **Mosquitto**, the MQTT broker the controller talks to over the lab network.
- **The bridge** (`bridge/`), which writes every reading to the daily CSV files in `../data/` (the
  data of record), buffers them in `../data/bridge.sqlite`, and syncs with admin.auselia.com every
  10 s: readings and events go up, settings and "water now" commands come down.

The controller waters on its own. If this PC, the bridge or the internet is down, the plants are
still watered with the last settings; you only lose the website view until it's back, and the
bridge then uploads everything it missed. If the bridge itself was down, the broker holds the
controller's messages until it reconnects.

## One-time setup

You need Docker (Docker Desktop on Windows or macOS, Docker Engine on Linux) and this repository.

1. **MQTT logins.** Create the password file with one login per user (pick your own passwords):

   ```bash
   cd server
   touch mosquitto/passwd
   docker run --rm -it -v "$PWD/mosquitto:/m" eclipse-mosquitto:2 mosquitto_passwd /m/passwd bridge
   docker run --rm -it -v "$PWD/mosquitto:/m" eclipse-mosquitto:2 mosquitto_passwd /m/passwd controller
   docker run --rm -it -v "$PWD/mosquitto:/m" eclipse-mosquitto:2 mosquitto_passwd /m/passwd viewer
   ```

   `mosquitto/acl` decides what each login may do: only the bridge can send settings and commands
   to the controller, and only the controller can publish readings. `passwd` is git-ignored.

2. **Bridge key.** Run `python bridge/make_key.py "lab PC"`. It prints a key and one line of SQL.
   Run the SQL in Supabase (project `auselia-irrigation` > SQL Editor). Keep the key for the next step.

3. **Settings file.** Copy `.env.example` to `.env` and fill in the bridge's MQTT password, the
   project's publishable key (Supabase > Project Settings > API Keys) and the bridge key.

4. **Start:**

   ```bash
   docker compose up -d
   docker compose logs -f bridge
   ```

   On a Linux host, first let the container write the data folder: `sudo chown -R 1000:1000 ../data`
   (Docker Desktop on Windows/macOS doesn't need this).

   Both services restart on their own after a reboot or a crash. Make sure Docker itself starts
   with the PC (Docker Desktop: Settings > General > Start when you sign in).

5. **Network.** Give the PC a fixed IP on the lab network and allow port 1883 in its firewall, for
   the lab network only. Never forward 1883 on the router. The controller is configured with this
   IP and the `controller` login.

## Checking it works without the controller

`tools/fake_controller.py` behaves like the controller (same messages, same safety limits) and
answers settings and "water now" from the website. Use it on a test broker, never alongside the
real controller:

```bash
pip install "paho-mqtt>=2.1,<3"
python tools/fake_controller.py --host localhost --user controller --password <controller password> --fast --alarm
```

Within a few seconds the website shows the controller online, the readings and a test alarm.

## Day to day

| What | Where |
|---|---|
| Today's readings | `data/YYYY-MM-DD.csv` (UTC day), one row per minute |
| Waterings, alarms, setting changes | `data/events-YYYY-MM.csv` |
| Is it running? | `docker compose ps`; the website's System page shows when this PC last synced |
| Logs | `docker compose logs --tail 100 bridge` |
| Update after a `git pull` | `docker compose up -d --build` |
| Watch the raw messages | `docker run --rm -it --network host eclipse-mosquitto:2 mosquitto_sub -h localhost -u viewer -P <pw> -t 'auselia/rig1/#' -v` |

Back up `data/` (the CSV files) somewhere off this PC; they are the record. `bridge.sqlite` can be
deleted at any time, the bridge rebuilds it (re-sending is harmless).

## Running the bridge without Docker

```bash
cd server/bridge
python -m venv .venv && .venv/bin/pip install -r requirements.txt
set -a; . ../.env; set +a        # or set the variables another way
.venv/bin/python -m auselia_bridge
```

Tests: `cd server/bridge && .venv/bin/python -m unittest discover -s tests`.
