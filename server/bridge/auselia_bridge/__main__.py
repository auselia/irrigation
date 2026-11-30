"""python -m auselia_bridge"""
from __future__ import annotations

import json
import logging
import signal
import sys

import paho.mqtt.client as mqtt

from .app import Bridge
from .settings import load

SUBSCRIBE = ["status", "telemetry", "event", "config/applied", "cmd/result"]


def main() -> int:
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(name)s: %(message)s")
    log = logging.getLogger("bridge")
    cfg = load()
    bridge = Bridge(cfg)
    if bridge.cloud is None:
        log.warning("SUPABASE_URL / SUPABASE_PUBLISHABLE_KEY / BRIDGE_KEY not set: recording CSVs only, no website sync")

    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="auselia-bridge", clean_session=False)
    if cfg.mqtt_password:
        client.username_pw_set(cfg.mqtt_user, cfg.mqtt_password)
    client.reconnect_delay_set(min_delay=1, max_delay=30)

    def on_connect(c, _userdata, _flags, reason_code, _props):
        if reason_code.is_failure:
            log.error("MQTT connect refused: %s", reason_code)
            return
        log.info("connected to MQTT %s:%s", cfg.mqtt_host, cfg.mqtt_port)
        for t in SUBSCRIBE:
            c.subscribe(cfg.prefix + t, qos=1)
        # Re-publish the last desired settings so a restarted broker still holds them.
        desired = bridge.store.get("desired_config")
        if desired:
            c.publish(cfg.prefix + "config/desired", json.dumps(desired), qos=1, retain=True)

    def on_message(_c, _u, m):
        try:
            bridge.handle(m.topic, m.payload)
        except Exception:  # one bad message must never stop the recorder
            log.exception("failed to handle message on %s", m.topic)

    def publish(sub: str, payload: dict, retain: bool):
        if sub == "config/desired":
            bridge.store.put("desired_config", payload)
        client.publish(cfg.prefix + sub, json.dumps(payload), qos=1, retain=retain)

    client.on_connect = on_connect
    client.on_message = on_message
    bridge.publish = publish
    client.connect_async(cfg.mqtt_host, cfg.mqtt_port, keepalive=30)
    client.loop_start()

    def shutdown(*_):
        log.info("stopping")
        bridge.stop()

    signal.signal(signal.SIGINT, shutdown)
    signal.signal(signal.SIGTERM, shutdown)
    try:
        bridge.run()
    finally:
        client.loop_stop()
        client.disconnect()
        bridge.store.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
