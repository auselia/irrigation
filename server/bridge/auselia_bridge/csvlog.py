"""Daily CSV files, the research data of record (docs/CONTRACT.md 2).

data/YYYY-MM-DD.csv        one row per telemetry message, fixed header (UTC day)
data/events-YYYY-MM.csv    one row per controller event

Files are only ever appended to. If an existing file has a different header (the column list
changed), new rows go to a sibling file (YYYY-MM-DD.2.csv, ...) instead of mixing layouts.
"""
from __future__ import annotations

import json
import os
from pathlib import Path
from typing import Any

from .columns import csv_cell

EVENT_HEADER = ["ts_utc", "boot_id", "seq", "kind", "target", "data_json"]


def _target(path: Path, header: str) -> Path:
    n = 1
    candidate = path
    while candidate.exists():
        with candidate.open("r", encoding="utf-8", newline="") as f:
            if f.readline().rstrip("\r\n") == header:
                return candidate
        n += 1
        candidate = path.with_name(f"{path.stem}.{n}{path.suffix}")
    return candidate


def _append(path: Path, header: list[str], cells: list[str]) -> Path:
    path.parent.mkdir(parents=True, exist_ok=True)
    head = ",".join(header)
    target = _target(path, head)
    new = not target.exists()
    with target.open("a", encoding="utf-8", newline="") as f:
        if new:
            f.write(head + "\n")
        f.write(",".join(cells) + "\n")
        f.flush()
        os.fsync(f.fileno())
    return target


class CsvLog:
    def __init__(self, data_dir: Path, columns: list[str]):
        self.dir = data_dir
        self.columns = columns

    def sample(self, ts: str, row: dict[str, Any]) -> Path:
        cells = [ts if c == "ts_utc" else csv_cell(row.get(c)) for c in self.columns]
        return _append(self.dir / f"{ts[:10]}.csv", self.columns, cells)

    def event(self, ev: dict[str, Any]) -> Path:
        cells = [
            csv_cell(ev["ts"]), csv_cell(ev["boot_id"]), csv_cell(ev["seq"]), csv_cell(ev["kind"]),
            csv_cell(ev.get("target", "")), csv_cell(json.dumps(ev.get("data", {}), separators=(",", ":"))),
        ]
        return _append(self.dir / f"events-{ev['ts'][:7]}.csv", EVENT_HEADER, cells)
