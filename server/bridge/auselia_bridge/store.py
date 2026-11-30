"""SQLite buffer: every sample and event the bridge has seen, and whether the cloud has it.

The CSV files are the record; this is what lets the bridge re-send after an internet outage
and keep its small bits of state (latest status, applied config, command results) across
restarts.
"""
from __future__ import annotations

import json
import sqlite3
import threading
from pathlib import Path
from typing import Any

SCHEMA = """
create table if not exists samples (
  ts text primary key, data text not null, uploaded integer not null default 0
);
create table if not exists events (
  boot_id text not null, seq integer not null, ts text not null, kind text not null,
  target text not null default '', data text not null default '{}', uploaded integer not null default 0,
  primary key (boot_id, seq)
);
create table if not exists results (
  id integer primary key, ok integer not null, error text
);
create table if not exists kv (key text primary key, value text not null);
create index if not exists samples_pending on samples(uploaded, ts);
create index if not exists events_pending on events(uploaded, ts);
"""


class Store:
    def __init__(self, path: Path):
        path.parent.mkdir(parents=True, exist_ok=True)
        # One connection shared by the MQTT thread and the sync loop, guarded by a lock.
        self._db = sqlite3.connect(str(path), check_same_thread=False, isolation_level=None)
        self._db.execute("pragma journal_mode=wal")
        self._db.executescript(SCHEMA)
        self._lock = threading.Lock()

    def close(self) -> None:
        self._db.close()

    # ---- writes from MQTT ----
    def add_sample(self, ts: str, data: dict[str, Any]) -> bool:
        """True if new (so the caller writes it to CSV exactly once)."""
        with self._lock:
            cur = self._db.execute("insert or ignore into samples (ts, data) values (?, ?)", (ts, json.dumps(data)))
            return cur.rowcount == 1

    def add_event(self, ev: dict[str, Any]) -> bool:
        with self._lock:
            cur = self._db.execute(
                "insert or ignore into events (boot_id, seq, ts, kind, target, data) values (?, ?, ?, ?, ?, ?)",
                (ev["boot_id"], ev["seq"], ev["ts"], ev["kind"], ev.get("target", ""), json.dumps(ev.get("data", {}))),
            )
            return cur.rowcount == 1

    def add_result(self, cmd_id: int, ok: bool, error: str | None) -> None:
        with self._lock:
            self._db.execute("insert or replace into results (id, ok, error) values (?, ?, ?)", (cmd_id, int(ok), error))

    def put(self, key: str, value: Any) -> None:
        with self._lock:
            self._db.execute("insert or replace into kv (key, value) values (?, ?)", (key, json.dumps(value)))

    def get(self, key: str, default: Any = None) -> Any:
        with self._lock:
            row = self._db.execute("select value from kv where key = ?", (key,)).fetchone()
        return json.loads(row[0]) if row else default

    # ---- reads/acks for the sync loop ----
    def pending(self, limit: int = 500) -> tuple[list[dict], list[dict], list[dict]]:
        with self._lock:
            s = self._db.execute("select ts, data from samples where uploaded = 0 order by ts limit ?", (limit,)).fetchall()
            e = self._db.execute(
                "select boot_id, seq, ts, kind, target, data from events where uploaded = 0 order by ts limit ?", (limit,)
            ).fetchall()
            r = self._db.execute("select id, ok, error from results order by id limit 20").fetchall()
        samples = [{"ts": ts, "data": json.loads(d)} for ts, d in s]
        events = [
            {"boot_id": b, "seq": q, "ts": ts, "kind": k, "target": t, "data": json.loads(d)} for b, q, ts, k, t, d in e
        ]
        results = [{"id": i, "ok": bool(ok), **({"error": err} if err else {})} for i, ok, err in r]
        return samples, events, results

    def ack(self, samples: list[dict], events: list[dict], results: list[dict]) -> None:
        with self._lock:
            self._db.executemany("update samples set uploaded = 1 where ts = ?", [(x["ts"],) for x in samples])
            self._db.executemany(
                "update events set uploaded = 1 where boot_id = ? and seq = ?", [(x["boot_id"], x["seq"]) for x in events]
            )
            self._db.executemany("delete from results where id = ?", [(x["id"],) for x in results])

    def backlog(self) -> tuple[int, int]:
        with self._lock:
            s = self._db.execute("select count(*) from samples where uploaded = 0").fetchone()[0]
            e = self._db.execute("select count(*) from events where uploaded = 0").fetchone()[0]
        return s, e

    def prune(self, keep_days: int = 30) -> None:
        """Uploaded rows older than keep_days are only needed in the CSVs."""
        with self._lock:
            self._db.execute(
                "delete from samples where uploaded = 1 and ts < strftime('%Y-%m-%dT%H:%M:%SZ', 'now', ?)", (f"-{keep_days} days",)
            )
            self._db.execute(
                "delete from events where uploaded = 1 and ts < strftime('%Y-%m-%dT%H:%M:%SZ', 'now', ?)", (f"-{keep_days} days",)
            )
