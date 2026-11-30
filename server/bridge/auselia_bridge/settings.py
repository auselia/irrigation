"""Configuration, all from environment variables (see server/.env.example)."""
from __future__ import annotations

import os
from dataclasses import dataclass
from pathlib import Path


@dataclass(frozen=True)
class Settings:
    mqtt_host: str
    mqtt_port: int
    mqtt_user: str
    mqtt_password: str
    prefix: str
    data_dir: Path
    columns_file: Path
    supabase_url: str
    publishable_key: str
    bridge_key: str
    sync_every_s: float

    @property
    def cloud_enabled(self) -> bool:
        return bool(self.supabase_url and self.publishable_key and self.bridge_key)


def load() -> Settings:
    env = os.environ.get
    # Defaults assume a repository checkout (server/bridge/auselia_bridge/settings.py); the
    # Docker image sets COLUMNS_FILE and DATA_DIR instead.
    parents = Path(__file__).resolve().parents
    repo = parents[3] if len(parents) > 3 else Path.cwd()
    return Settings(
        mqtt_host=env("MQTT_HOST", "localhost"),
        mqtt_port=int(env("MQTT_PORT", "1883")),
        mqtt_user=env("MQTT_USER", "bridge"),
        mqtt_password=env("MQTT_PASSWORD", ""),
        prefix=env("MQTT_PREFIX", "auselia/rig1/").rstrip("/") + "/",
        data_dir=Path(env("DATA_DIR") or repo / "data"),
        columns_file=Path(env("COLUMNS_FILE") or repo / "config" / "columns.json"),
        supabase_url=env("SUPABASE_URL", "").rstrip("/"),
        publishable_key=env("SUPABASE_PUBLISHABLE_KEY", ""),
        bridge_key=env("BRIDGE_KEY", ""),
        sync_every_s=float(env("SYNC_EVERY_S", "10")),
    )
