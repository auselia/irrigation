"""A stand-in for the ESP32 controller that follows docs/CONTRACT.md, for testing the bridge
and the website before the firmware exists. Never connect it to a broker the real controller
uses: both would answer to the same topics.

    pip install "paho-mqtt>=2.1,<3"
    python tools/fake_controller.py --host localhost --user controller --password ... [--fast]

--fast sends telemetry every 5 s instead of every 60 s (timestamps stay real).
"""
from __future__ import annotations

import argparse
import json
import random
import secrets
import threading
import time
from datetime import datetime, timezone

import paho.mqtt.client as mqtt

# Same hard limits as the firmware will compile in (docs/CONTRACT.md 1.4).
HARD = {"max_dose_ml": (1, 300), "max_daily_ml": (0, 2000), "max_pulse_s": (1, 60), "duration_s": (0, 600), "target_g": (100, 30000)}


def now_iso() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


class Fake:
    def __init__(self, client: mqtt.Client, prefix: str, fast: bool = False):
        self.c, self.p, self.fast = client, prefix, fast
        self.boot_id = secrets.token_hex(2)
        self.seq = 0
        self.started = time.time()
        self.config: dict = {"version": 0, "plants": {}}
        self.weights = {"p1": 2100.0, "p2": 1700.0}
        self.lock = threading.Lock()

    def pub(self, sub: str, msg: dict, retain: bool = False, qos: int = 1) -> None:
        self.c.publish(self.p + sub, json.dumps(msg), qos=qos, retain=retain)

    def event(self, kind: str, target: str = "", **data) -> None:
        with self.lock:
            self.seq += 1
            seq = self.seq
        self.pub("event", {"ts": now_iso(), "boot_id": self.boot_id, "seq": seq, "kind": kind, "target": target, "data": data})

    def status(self) -> None:
        self.pub("status", {"online": True, "ts": now_iso(), "fw": "fake-0.1", "uptime_s": int(time.time() - self.started),
                            "boot_id": self.boot_id, "ntp_synced": True, "ip": "127.0.0.1",
                            "config_version": self.config.get("version", 0), "free_heap": 180000, "modbus_errors_1h": 0}, retain=True)

    def telemetry(self) -> None:
        with self.lock:
            for k in self.weights:
                self.weights[k] -= random.uniform(0.05, 0.15)  # transpiration
            w = dict(self.weights)
        t = 21 + 3 * random.random()
        self.pub("telemetry", {
            # Real controller: aligned to the minute. Fast mode keeps the seconds so rows don't collide.
            "ts": datetime.now(timezone.utc).replace(**({} if self.fast else {"second": 0})).strftime("%Y-%m-%dT%H:%M:%SZ"),
            "scales": {k: {"raw": int(500000 + v * 137), "weight_g": round(v, 1), "stable": True, "ok": True} for k, v in w.items()},
            "soil": {k: {"moisture_pct": round(20 + v / 100, 1), "t_c": 18.5, "ec_us_cm": 400, "ok": True} for k, v in w.items()},
            "air": {"t_c": round(t, 1), "rh_pct": round(55 + 10 * random.random(), 1), "ok": True},
            "relays": {"p1": False, "p2": False, "em": False, "l40": False},
            "lockouts": [],
        })

    def apply_config(self, cfg: dict) -> None:
        errors = []
        for pid, p in (cfg.get("plants") or {}).items():
            for k in ("max_dose_ml", "max_daily_ml", "target_g"):
                v = p.get(k)
                if v is not None and not (HARD[k][0] <= v <= HARD[k][1]):
                    errors.append(f"{pid}.{k} {v} outside {HARD[k]}")
        mp = (cfg.get("safety") or {}).get("max_pulse_s")
        if mp is not None and not (HARD["max_pulse_s"][0] <= mp <= HARD["max_pulse_s"][1]):
            errors.append(f"safety.max_pulse_s {mp} outside {HARD['max_pulse_s']}")
        v = cfg.get("version")
        if errors:
            self.pub("config/applied", {"version": v, "ok": False, "errors": errors}, retain=True)
            self.event("config_rejected", version=v, errors=errors)
        else:
            self.config = cfg
            self.pub("config/applied", {"version": v, "ok": True}, retain=True)
            self.event("config_applied", version=v)
        print(f"settings v{v}: {'rejected ' + str(errors) if errors else 'applied'}")

    def command(self, cmd: dict) -> None:
        cid, kind, target = cmd.get("id"), cmd.get("kind"), cmd.get("target")
        issued = cmd.get("issued_at", "")
        try:
            age = time.time() - datetime.fromisoformat(issued.replace("Z", "+00:00")).timestamp()
        except ValueError:
            age = 1e9
        if age > 120:
            self.pub("cmd/result", {"id": cid, "ok": False, "error": "too_old"})
            return
        if kind == "dose" and target in self.weights:
            p = (self.config.get("plants") or {}).get(target) or {}
            ml = min(float(cmd.get("ml", 0)), float(p.get("max_dose_ml") or 0))
            if ml <= 0:
                self.pub("cmd/result", {"id": cid, "ok": False, "error": "not_configured"})
                return
            with self.lock:
                before = self.weights[target]
            self.event("watering_start", target, reason="manual", weight_before_g=round(before, 1))
            time.sleep(2)
            with self.lock:
                self.weights[target] += ml * random.uniform(0.95, 1.02)
                after = self.weights[target]
            flow = float(p.get("pump_ml_per_s") or 2)
            self.event("watering_end", target, pump_s=round(ml / flow, 1), pulses=1, weight_before_g=round(before, 1),
                       weight_after_g=round(after, 1), delivered_g=round(after - before, 1), stop="dose_cap")
            self.pub("cmd/result", {"id": cid, "ok": True})
        elif kind == "reset_alarm":
            self.event("alarm_clear", target, code=cmd.get("code"))
            self.pub("cmd/result", {"id": cid, "ok": True})
        else:
            self.pub("cmd/result", {"id": cid, "ok": False, "error": "unknown_command"})


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="localhost")
    ap.add_argument("--port", type=int, default=1883)
    ap.add_argument("--user", default="controller")
    ap.add_argument("--password", default="")
    ap.add_argument("--prefix", default="auselia/rig1/")
    ap.add_argument("--fast", action="store_true")
    ap.add_argument("--alarm", action="store_true", help="raise a no_weight_gain alarm on p2 at start")
    a = ap.parse_args()

    c = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="auselia-fake-controller")
    if a.password:
        c.username_pw_set(a.user, a.password)
    c.will_set(a.prefix + "status", json.dumps({"online": False}), qos=1, retain=True)
    fake = Fake(c, a.prefix, a.fast)

    def on_connect(cl, _u, _f, rc, _p):
        print("connected:", rc)
        cl.subscribe(a.prefix + "config/desired", qos=1)
        cl.subscribe(a.prefix + "cmd", qos=1)

    def on_message(_cl, _u, m):
        msg = json.loads(m.payload)
        if m.topic.endswith("config/desired"):
            fake.apply_config(msg)
        else:
            threading.Thread(target=fake.command, args=(msg,), daemon=True).start()

    c.on_connect, c.on_message = on_connect, on_message
    c.connect(a.host, a.port, keepalive=30)
    c.loop_start()
    time.sleep(1)
    fake.event("boot", fw="fake-0.1", reset_reason="power_on")
    if a.alarm:
        fake.event("alarm", "p2", code="no_weight_gain", message="no gain after 3 pulses")
    period = 5 if a.fast else 60
    last_status = 0.0
    try:
        while True:
            if time.time() - last_status >= 30:
                fake.status()
                last_status = time.time()
            fake.telemetry()
            time.sleep(period)
    except KeyboardInterrupt:
        pass
    finally:
        c.publish(a.prefix + "status", json.dumps({"online": False}), qos=1, retain=True)
        c.loop_stop()


if __name__ == "__main__":
    main()
