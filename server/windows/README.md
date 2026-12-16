# Lab PC setup as installed (Windows 11, microelectronica-win)

The lab PC has no Docker, so the broker and the bridge run natively. This is what is installed
(December 2026) and how to rebuild it.

| Piece | Where |
|---|---|
| Mosquitto 2.1.4 (Windows service `mosquitto`, automatic) | `C:\Program Files\mosquitto`, config copied from `mosquitto.conf` here (the original kept as `mosquitto.conf.original`) |
| Logins and ACL | `C:\auselia\mosquitto\passwd` (users bridge, controller, viewer), `C:\auselia\mosquitto\acl` (= `server/mosquitto/acl`); folder readable by Administrators and SYSTEM only |
| Bridge | `C:\auselia\irrigation` (git clone), Python venv `C:\auselia\venv`, settings `C:\auselia\bridge.env` (Administrators/SYSTEM only) |
| Bridge runner | `C:\auselia\run-bridge.ps1` (= `run-bridge.ps1` here), started at boot by the scheduled task "Auselia bridge" as SYSTEM, restarts the bridge if it exits; log `C:\auselia\bridge.log` |
| Data of record | `C:\auselia\data\YYYY-MM-DD.csv`, `events-YYYY-MM.csv` (back these up) |
| Firewall | Inbound TCP 1883 and UDP 123 allowed only on the `Ethernet` adapter from `192.168.1.0/24` (rules "Auselia MQTT/NTP (lab switch)") |
| Time | Windows Time serves NTP to the lab switch (NtpServer enabled, AnnounceFlags 5) and itself syncs from time.windows.com / pool.ntp.org over Wi-Fi |

## Network

The lab switch (`192.168.1.0/24`) has no DHCP server and no router: the PC is `192.168.1.126`, the
controller `192.168.1.50` (static, in `firmware/include/site_config.h`). The PC reaches the internet
over campus Wi-Fi only. The controller also joins campus Wi-Fi (2.4 GHz) for its own internet path.

## Turning on website sync

`bridge.env` has `SUPABASE_URL`, `SUPABASE_PUBLISHABLE_KEY` and `BRIDGE_KEY` empty: the bridge
records CSVs only. Once the Supabase project is active, make a key with
`python server/bridge/make_key.py "lab PC"`, run its SQL in Supabase, fill the three values in and
restart the task: `Stop-ScheduledTask "Auselia bridge"; Start-ScheduledTask "Auselia bridge"`.

## Updating the bridge

```powershell
cd C:\auselia\irrigation; git pull
Stop-ScheduledTask "Auselia bridge"; Start-ScheduledTask "Auselia bridge"
```
