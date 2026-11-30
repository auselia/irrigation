"""bridge-sync client (docs/CONTRACT.md 3). Plain urllib: no extra dependency."""
from __future__ import annotations

import json
import urllib.error
import urllib.request
from typing import Any


class CloudError(Exception):
    pass


class Cloud:
    def __init__(self, supabase_url: str, publishable_key: str, bridge_key: str, timeout_s: float = 20):
        self.url = f"{supabase_url}/functions/v1/bridge-sync"
        self.headers = {
            "apikey": publishable_key,
            "x-bridge-key": bridge_key,
            "Content-Type": "application/json",
        }
        self.timeout_s = timeout_s

    def sync(self, body: dict[str, Any]) -> dict[str, Any]:
        data = json.dumps(body, separators=(",", ":")).encode()
        req = urllib.request.Request(self.url, data=data, headers=self.headers, method="POST")
        try:
            with urllib.request.urlopen(req, timeout=self.timeout_s) as res:
                return json.loads(res.read())
        except urllib.error.HTTPError as e:
            detail = e.read()[:300].decode(errors="replace")
            raise CloudError(f"HTTP {e.code}: {detail}") from e
        except (urllib.error.URLError, TimeoutError, OSError, ValueError) as e:
            raise CloudError(str(e)) from e
