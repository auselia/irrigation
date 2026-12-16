"""The bridge: subscribes to the controller, writes CSV + SQLite, and syncs with the website.

Two threads: paho's network loop (MQTT callbacks) and the sync loop in run(). Nothing here
decides anything about watering; the controller does. The bridge only records and relays.
"""
from __future__ import annotations

import json
import logging
import threading
import time
from typing import Any, Callable

from .cloud import Cloud, CloudError
from .columns import flatten, keep_known, load_columns, now_second, parse_ts
from .csvlog import CsvLog
from .settings import Settings
from .store import Store

log = logging.getLogger("bridge")

MAX_BACKOFF_S = 300


class Bridge:
    def __init__(self, cfg: Settings, store: Store | None = None, cloud: Cloud | None = None):
        self.cfg = cfg
        self.columns = load_columns(cfg.columns_file)
        self.csv = CsvLog(cfg.data_dir, self.columns)
        self.store = store or Store(cfg.data_dir / "bridge.sqlite")
        self.cloud = cloud if cloud is not None else (
            Cloud(cfg.supabase_url, cfg.publishable_key, cfg.bridge_key) if cfg.cloud_enabled else None
        )
        self.publish: Callable[[str, dict, bool], None] = lambda topic, payload, retain: None
        self._stop = threading.Event()

    # ---------------- incoming MQTT ----------------
    def handle(self, topic: str, payload: bytes) -> None:
        sub = topic[len(self.cfg.prefix):] if topic.startswith(self.cfg.prefix) else topic
        try:
            msg = json.loads(payload)
        except ValueError:
            log.warning("ignoring non-JSON message on %s", topic)
            return
        if not isinstance(msg, dict):
            return
        if sub == "telemetry":
            self.on_telemetry(msg)
        elif sub == "event":
            self.on_event(msg)
        elif sub == "status":
            self.store.put("status", msg)
        elif sub == "config/applied":
            self.store.put("applied", msg)
        elif sub == "cmd/result":
            cid = msg.get("id")
            if isinstance(cid, int):
                err = msg.get("error")
                self.store.add_result(cid, msg.get("ok") is True, str(err)[:200] if err else None)

    def on_telemetry(self, msg: dict[str, Any]) -> None:
        ts, row = flatten(msg)
        if row.pop("clock_from_bridge", False):
            log.warning("controller clock not set (ts=%r); stamped with the bridge's time %s", msg.get("ts"), ts)
        unknown = set(row) - set(self.columns)
        if unknown:
            log.warning("dropping fields not in config/columns.json: %s", sorted(unknown))
        row = keep_known(row, self.columns)
        if self.store.add_sample(ts, row):
            self.csv.sample(ts, row)

    def on_event(self, msg: dict[str, Any]) -> None:
        boot, seq, kind = msg.get("boot_id"), msg.get("seq"), msg.get("kind")
        if not isinstance(boot, str) or not isinstance(seq, int) or not isinstance(kind, str):
            log.warning("ignoring malformed event: %s", str(msg)[:200])
            return
        ts = parse_ts(msg.get("ts"))
        if ts is None:
            # Controller clock not set yet (e.g. the boot event before NTP): keep the event,
            # stamped with the bridge's own time.
            ts = now_second()
            log.warning("event %s %s had no valid time; stamped %s", boot, seq, ts)
        ev = {"boot_id": boot, "seq": seq, "ts": ts, "kind": kind,
              "target": str(msg.get("target") or ""), "data": msg.get("data") if isinstance(msg.get("data"), dict) else {}}
        if self.store.add_event(ev):
            self.csv.event(ev)

    # ---------------- sync with the website ----------------
    def sync_once(self) -> dict[str, Any] | None:
        if self.cloud is None:
            return None
        samples, events, results = self.store.pending()
        body: dict[str, Any] = {"samples": samples, "events": events, "results": results}
        status, applied = self.store.get("status"), self.store.get("applied")
        if status:
            body["status"] = status
        if applied:
            body["applied"] = applied
        res = self.cloud.sync(body)
        if not res.get("ok"):
            raise CloudError(f"unexpected response: {str(res)[:200]}")
        self.store.ack(samples, events, results)

        config = res.get("config")
        if isinstance(config, dict) and isinstance(config.get("version"), int):
            # The website repeats it until the controller applies it; publish once per version.
            # Retained, so the controller also gets it on every reconnect.
            if self.store.get("desired_version") != config["version"]:
                log.info("new settings version %s from the website", config["version"])
                self.publish("config/desired", config, True)
                self.store.put("desired_version", config["version"])
        for cmd in res.get("commands") or []:
            if isinstance(cmd, dict):
                log.info("command %s: %s %s", cmd.get("id"), cmd.get("kind"), cmd.get("target"))
                self.publish("cmd", cmd, False)
        return res

    def run(self) -> None:
        backoff = self.cfg.sync_every_s
        last_prune = 0.0
        while not self._stop.is_set():
            try:
                res = self.sync_once()
                backoff = self.cfg.sync_every_s
                if res is not None:
                    s, e = self.store.backlog()
                    # Still catching up after an outage: go again right away.
                    if s or e:
                        log.info("backfilling: %s samples, %s events left", s, e)
                        backoff = 0.5
            except CloudError as e:
                backoff = min(MAX_BACKOFF_S, max(self.cfg.sync_every_s, backoff * 2))
                log.warning("sync failed (%s); retrying in %.0f s. CSVs keep being written.", e, backoff)
            if time.time() - last_prune > 86400:
                self.store.prune()
                last_prune = time.time()
            self._stop.wait(backoff)

    def stop(self) -> None:
        self._stop.set()
