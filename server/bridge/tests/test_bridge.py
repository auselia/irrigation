"""python -m unittest discover -s tests   (from server/bridge)"""
from __future__ import annotations

import csv
import json
import tempfile
import unittest
from dataclasses import replace
from pathlib import Path

from auselia_bridge.app import Bridge
from auselia_bridge.cloud import CloudError
from auselia_bridge.columns import csv_cell, flatten, load_columns, vpd_kpa
from auselia_bridge.settings import load

ROOT = Path(__file__).resolve().parents[3]

TELEMETRY = {
    "ts": "2026-11-29T14:03:00Z",
    "scales": {
        "p1": {"raw": 812345, "weight_g": 2140.3, "stable": True, "ok": True},
        "p2": {"raw": 790112, "weight_g": 1987.0, "stable": False, "ok": False},
    },
    "soil": {"p1": {"moisture_pct": 31.2, "t_c": 18.4, "ec_us_cm": 410, "ok": True}},
    "air": {"t_c": 25.0, "rh_pct": 50.0, "ok": True},
    "relays": {"p1": False, "p2": True, "em": False, "l40": False},
    "lockouts": ["p2"],
}


class FakeCloud:
    def __init__(self, responses=None, fail=False):
        self.bodies = []
        self.responses = responses or []
        self.fail = fail

    def sync(self, body):
        self.bodies.append(json.loads(json.dumps(body)))
        if self.fail:
            raise CloudError("offline")
        return self.responses.pop(0) if self.responses else {"ok": True, "config": None, "commands": []}


def make_bridge(tmp: Path, cloud=None) -> Bridge:
    cfg = replace(load(), data_dir=tmp, columns_file=ROOT / "config" / "columns.json", prefix="auselia/rig1/")
    b = Bridge(cfg, cloud=cloud)
    b.published = []
    b.publish = lambda sub, payload, retain: b.published.append((sub, payload, retain))
    return b


def send(b: Bridge, sub: str, msg) -> None:
    b.handle("auselia/rig1/" + sub, json.dumps(msg).encode())


class ColumnsTest(unittest.TestCase):
    def test_flatten_matches_contract(self):
        ts, row = flatten(TELEMETRY)
        self.assertEqual(ts, "2026-11-29T14:03:00Z")
        self.assertEqual(row["p1_weight_g"], 2140.3)
        self.assertIs(row["p1_stable"], True)
        self.assertIsNone(row["p2_weight_g"])  # ok: false -> nulls
        self.assertEqual(row["p1_soil_ec_us_cm"], 410)
        self.assertAlmostEqual(row["air_vpd_kpa"], 1.584, places=2)
        self.assertIs(row["relay_p2"], True)
        self.assertEqual(row["lockouts"], "p2")
        cols = set(load_columns(ROOT / "config" / "columns.json"))
        self.assertTrue(set(row) <= cols, set(row) - cols)

    def test_bad_clock_uses_bridge_time(self):
        ts, row = flatten({"ts": "2000-01-01T00:00:00Z"})
        self.assertTrue(row["clock_from_bridge"])
        self.assertTrue(ts.startswith("20") and ts.endswith(":00Z"))

    def test_csv_cells(self):
        self.assertEqual(csv_cell(None), "")
        self.assertEqual(csv_cell(True), "true")
        self.assertEqual(csv_cell("=1+1"), "'=1+1")
        self.assertEqual(csv_cell('a,"b"'), '"a,""b"""')
        self.assertEqual(vpd_kpa(25, 100), 0)


class BridgeTest(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        self.bridges = []

    def tearDown(self):
        for b in self.bridges:
            b.store.close()

    def test_telemetry_writes_csv_once(self):
        b = make_bridge(self.tmp)
        self.bridges.append(b)
        send(b, "telemetry", TELEMETRY)
        send(b, "telemetry", TELEMETRY)  # duplicate delivery
        rows = list(csv.DictReader((self.tmp / "2026-11-29.csv").open()))
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0]["ts_utc"], "2026-11-29T14:03:00Z")
        self.assertEqual(rows[0]["p1_weight_g"], "2140.3")
        self.assertEqual(rows[0]["p2_weight_g"], "")
        self.assertEqual(list(rows[0].keys()), load_columns(ROOT / "config" / "columns.json"))

    def test_events_csv_and_bad_events_ignored(self):
        b = make_bridge(self.tmp)
        self.bridges.append(b)
        ev = {"ts": "2026-11-29T14:00:41Z", "boot_id": "7f3a", "seq": 1, "kind": "watering_end", "target": "p1",
              "data": {"delivered_g": 128.7, "stop": "target_reached"}}
        send(b, "event", ev)
        send(b, "event", ev)
        send(b, "event", {"kind": "boot"})  # no boot_id/seq: dropped
        send(b, "event", {"ts": "1970-01-01T00:00:05Z", "boot_id": "ab12cd34", "seq": 1, "kind": "boot"})  # kept
        b.handle("auselia/rig1/event", b"not json")
        rows = list(csv.DictReader((self.tmp / "events-2026-11.csv").open()))
        self.assertEqual(len(rows), 1)
        self.assertEqual(b.store.backlog(), (0, 2))  # the clockless boot event is kept too
        self.assertEqual(json.loads(rows[0]["data_json"])["delivered_g"], 128.7)

    def test_header_change_goes_to_new_file(self):
        (self.tmp / "2026-11-29.csv").write_text("ts_utc,old_layout\n2026-11-29T00:00:00Z,1\n")
        b = make_bridge(self.tmp)
        self.bridges.append(b)
        send(b, "telemetry", TELEMETRY)
        self.assertTrue((self.tmp / "2026-11-29.2.csv").exists())
        self.assertEqual((self.tmp / "2026-11-29.csv").read_text().count("\n"), 2)

    def test_sync_uploads_acks_and_relays(self):
        cloud = FakeCloud([
            {"ok": True, "config": {"version": 3, "plants": {}}, "commands": [{"id": 9, "kind": "dose", "target": "p1", "ml": 50}]},
            {"ok": True, "config": {"version": 3, "plants": {}}, "commands": []},
        ])
        b = make_bridge(self.tmp, cloud)
        self.bridges.append(b)
        send(b, "status", {"online": True, "fw": "0.1.0"})
        send(b, "telemetry", TELEMETRY)
        send(b, "cmd/result", {"id": 8, "ok": False, "error": "locked_out"})
        b.sync_once()
        body = cloud.bodies[0]
        self.assertEqual(len(body["samples"]), 1)
        self.assertEqual(body["samples"][0]["data"]["p1_weight_g"], 2140.3)
        self.assertEqual(body["status"]["fw"], "0.1.0")
        self.assertEqual(body["results"], [{"id": 8, "ok": False, "error": "locked_out"}])
        self.assertEqual([p[0] for p in b.published], ["config/desired", "cmd"])
        self.assertTrue(b.published[0][2], "settings must be retained")
        b.sync_once()
        self.assertEqual(cloud.bodies[1]["samples"], [])  # acked, not re-sent
        self.assertEqual(cloud.bodies[1]["results"], [])
        self.assertEqual(len(b.published), 2)  # same version not re-published

    def test_offline_keeps_everything_for_later(self):
        cloud = FakeCloud(fail=True)
        b = make_bridge(self.tmp, cloud)
        self.bridges.append(b)
        send(b, "telemetry", TELEMETRY)
        with self.assertRaises(CloudError):
            b.sync_once()
        self.assertEqual(b.store.backlog(), (1, 0))
        self.assertTrue((self.tmp / "2026-11-29.csv").exists())
        cloud.fail = False
        b.sync_once()
        self.assertEqual(b.store.backlog(), (0, 0))


if __name__ == "__main__":
    unittest.main()
