"""Telemetry message -> flat CSV row (docs/CONTRACT.md 1.2 and 2)."""
from __future__ import annotations

import json
import math
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

Row = dict[str, Any]


def load_columns(path: Path) -> list[str]:
    cols = json.loads(path.read_text())["columns"]
    assert cols[0] == "ts_utc", "first column must be ts_utc"
    return cols


def vpd_kpa(t_c: float, rh_pct: float) -> float:
    """Vapour pressure deficit (Tetens). Same formula as the website."""
    es = 0.6108 * math.exp(17.27 * t_c / (t_c + 237.3))
    return round(es * (1 - rh_pct / 100) * 1000) / 1000


def _num(v: Any) -> float | int | None:
    if isinstance(v, bool) or v is None:
        return None
    if isinstance(v, (int, float)) and math.isfinite(v):
        return v
    return None


def parse_ts(v: Any) -> str | None:
    """ISO-8601 UTC with Z, or None if missing or clearly wrong (no NTP yet: before 2026)."""
    if not isinstance(v, str):
        return None
    try:
        d = datetime.fromisoformat(v.replace("Z", "+00:00"))
    except ValueError:
        return None
    if d.tzinfo is None:
        d = d.replace(tzinfo=timezone.utc)
    d = d.astimezone(timezone.utc)
    if d.year < 2026:
        return None
    return d.strftime("%Y-%m-%dT%H:%M:%SZ")


def now_second() -> str:
    return datetime.now(timezone.utc).replace(microsecond=0).strftime("%Y-%m-%dT%H:%M:%SZ")


def now_minute() -> str:
    return datetime.now(timezone.utc).replace(second=0, microsecond=0).strftime("%Y-%m-%dT%H:%M:%SZ")


def flatten(msg: dict[str, Any]) -> tuple[str, Row]:
    """Returns (ts, row) where row has only the columns this message carries.

    A device with ok=false contributes nulls. If the controller's clock is not trustworthy the
    row is stamped with the bridge's own minute (and `clock_from_bridge` is set).
    """
    row: Row = {}
    ts = parse_ts(msg.get("ts"))
    if ts is None:
        ts = now_minute()
        row["clock_from_bridge"] = True

    for pid, s in (msg.get("scales") or {}).items():
        if not isinstance(s, dict):
            continue
        ok = s.get("ok", True) is not False
        row[f"{pid}_raw"] = _num(s.get("raw")) if ok else None
        row[f"{pid}_weight_g"] = _num(s.get("weight_g")) if ok else None
        if pid != "jug":
            row[f"{pid}_stable"] = bool(s.get("stable")) if ok and "stable" in s else None

    for pid, s in (msg.get("soil") or {}).items():
        if not isinstance(s, dict):
            continue
        ok = s.get("ok", True) is not False
        for k in ("moisture_pct", "t_c", "ec_us_cm"):
            row[f"{pid}_soil_{k}"] = _num(s.get(k)) if ok else None

    air = msg.get("air")
    if isinstance(air, dict):
        ok = air.get("ok", True) is not False
        t, rh = (_num(air.get("t_c")), _num(air.get("rh_pct"))) if ok else (None, None)
        row["air_t_c"], row["air_rh_pct"] = t, rh
        row["air_vpd_kpa"] = vpd_kpa(t, rh) if t is not None and rh is not None else None

    for rid, on in (msg.get("relays") or {}).items():
        if isinstance(on, bool):
            row[f"relay_{rid}"] = on

    lock = msg.get("lockouts")
    if isinstance(lock, list):
        row["lockouts"] = ";".join(str(x) for x in lock if isinstance(x, str))
    return ts, row


def keep_known(row: Row, columns: list[str]) -> Row:
    """Only contract columns go to CSV and the cloud; anything else is dropped (and logged by caller)."""
    known = set(columns)
    return {k: v for k, v in row.items() if k in known}


def csv_cell(v: Any) -> str:
    if v is None:
        return ""
    if isinstance(v, bool):
        return "true" if v else "false"
    s = str(v)
    if isinstance(v, str) and s[:1] in ("=", "+", "-", "@", "\t", "\r"):
        s = "'" + s
    if any(c in s for c in ',"\n\r'):
        s = '"' + s.replace('"', '""') + '"'
    return s
