#!/usr/bin/env python3
"""
commandRole of the MQTT settings (docs/API.md 8.1), with hub_daemon_test and the mock broker: what
commands from the broker may do.

- a settings file without it, or with a value this firmware does not know: admin, as before;
- POST /api/mqtt-save takes admin and user, refuses anything else, and applies it without a restart;
- as user, every topic the Hub listens on does what the user role may do and nothing else, a
  refused <base>/cmd is answered 403, and refused topics without a reply do not fill the log;
- the Home Assistant entities that need admin are left out as user, removed when they were
  announced, and come back with admin.
"""

import json
import os
import shutil
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hub_harness import SAMPLE_CONFIG, HubHarness  # noqa: E402
from mock_mqtt import MockBroker, MockClient  # noqa: E402
from test_route_roles import WS_ALLOWED, WS_REFUSED  # noqa: E402

PORT = 9762
BASE = "harmony/hub"
PRONTO = "0000 006D 0002 0000 0157 00AC 0016 0016"
REFUSED = "refused: it needs the admin role"
USER_ENTITIES = {"select/role-test_activity", "sensor/role-test_activity_id", "sensor/role-test_ip",
                 "sensor/role-test_firmware", "sensor/role-test_ir_devices", "sensor/role-test_ir_commands",
                 "button/role-test_power_off"}
ADMIN_ENTITIES = {"select/role-test_led", "button/role-test_sync"} | {
    "button/role-test_remote_%d_sleep" % slot for slot in range(1, 7)}
failed = 0


def check(cond, name, detail=""):
    global failed
    print("  %s %s%s" % ("PASS" if cond else "FAIL", name, "" if cond else " %s" % (detail,)))
    if not cond:
        failed += 1


def wait_for(fn, timeout=10.0):
    deadline = time.monotonic() + timeout
    while True:
        value = fn()
        if value or time.monotonic() > deadline:
            return value
        time.sleep(0.05)


class Bench:
    """The Hub, the broker, and a client that publishes to the Hub's topics"""

    def __init__(self, hub, broker, log_path):
        self.hub, self.broker, self.log_path = hub, broker, log_path
        self.client = MockClient("127.0.0.1", broker.port, "publisher")
        self.client.subscribe(BASE + "/cmd/response")
        self.next_id = 0

    def publish(self, topic, payload):
        self.client.publish(topic, payload if isinstance(payload, str) else json.dumps(payload), qos=1)

    def request(self, topic, body):
        """The reply to one request on <base>/cmd or <base>/ir/raw"""
        self.next_id += 1
        rid = "r%d" % self.next_id
        self.publish(topic, dict(body, id=rid))
        m = self.client.wait_for(BASE + "/cmd/response", 10, lambda p: json.loads(p).get("id") == rid)
        return json.loads(m[1]) if m else None

    def handled(self):
        """Returns once the Hub has read everything published before"""
        assert self.request(BASE + "/cmd", {"action": "ping"}), "the Hub does not answer a ping"

    def published(self, mark, topic, text=b""):
        return [e for e in self.broker.since_events(mark) if e[1] == "publish" and e[3] == topic and text in e[4]]

    def status(self):
        return self.hub.http_get("/api/mqtt-status")[1]

    def save(self, **fields):
        """Saves MQTT settings and waits until the Hub is back at the broker"""
        mark = self.broker.event_mark()
        code, answer = self.hub.http_post("/api/mqtt-save", fields)
        assert code == 200 and self.broker.wait_hub_ready(mark), "not saved or not back: %s" % (answer,)
        return mark

    def log(self):
        with open(self.log_path, errors="replace") as f:
            return f.read()

    def entities(self):
        return {t.split("/", 1)[1].rsplit("/", 1)[0] for t in list(self.broker.retained)
                if t.startswith("homeassistant/")}


def report(seq, power):
    return {"reporter": "ha", "session": 1, "seq": seq, "states": [{"device": "1", "available": True, "power": power}]}


def power_of(bench):
    entries = bench.hub.http_get("/api/device-state")[1].get("devices", [])
    return next((e.get("power") for e in entries if str(e.get("device")) == "1"), None)


def user_topics(bench):
    """The topics whose REST twin a user may use: they work in both modes"""
    def state(want):
        return lambda: json.loads(bench.broker.retained.get(BASE + "/activity_state", b"{}")).get("state") == want

    mark = bench.broker.event_mark()
    bench.publish(BASE + "/send_command", {"deviceId": "1", "command": "VolumeUp"})
    check(wait_for(lambda: bench.published(mark, BASE + "/device_command", b'"VolumeUp"')), "send_command sends")
    bench.publish(BASE + "/command/1/VolumeDown", "")
    check(wait_for(lambda: bench.published(mark, BASE + "/device_command", b'"VolumeDown"')), "command/<device>/<command> sends")
    before = bench.log().count("IR Pronto simulated")
    bench.publish("harmony/ir/pronto", PRONTO)
    check(wait_for(lambda: bench.log().count("IR Pronto simulated") > before), "harmony/ir/pronto sends")
    r = bench.request(BASE + "/ir/raw", {"frequency": 38000, "timings": [9000, -4500, 560, -560], "port": 1})
    check(r and r.get("ok") is True, "ir/raw sends", r)
    bench.publish(BASE + "/activity/set", "Watch TV")
    check(wait_for(state(2), 20), "activity/set starts an activity")
    bench.publish(BASE + "/sleep_timer/set", "30")
    check(wait_for(lambda: b'"active":true' in bench.broker.retained.get(BASE + "/sleep_timer", b"")), "sleep_timer/set starts the timer")
    bench.publish(BASE + "/sleep_timer/set", "0")
    check(wait_for(lambda: b'"active":false' in bench.broker.retained.get(BASE + "/sleep_timer", b"")), "sleep_timer/set 0 cancels it")
    bench.publish(BASE + "/activity/set", "PowerOff")
    check(wait_for(state(0), 20), "activity/set PowerOff stops it")


def admin_topics(bench, allowed, led, seq, power):
    """The topics whose REST twin needs admin: they work (allowed) or change nothing"""
    word = "works" if allowed else "is refused"
    led_before, power_before = bench.hub.http_get("/api/settings")[1]["led_mode"], power_of(bench)
    assert led != led_before and power != power_before, "the test must ask for a change"
    mark, sleeps = bench.broker.event_mark(), bench.log().count("MQTT rf_sleep:")
    bench.publish(BASE + "/led/set", led)
    bench.publish(BASE + "/device_state/report", report(seq, power))
    bench.publish(BASE + "/remote/2/sleep", "PRESS")
    bench.publish(BASE + "/remote/sleep", "PRESS")
    bench.publish(BASE + "/sync", "PRESS")
    bench.handled()
    check(bench.hub.http_get("/api/settings")[1]["led_mode"] == (led if allowed else led_before), "led/set " + word)
    check(power_of(bench) == (power if allowed else power_before), "device_state/report " + word, power_of(bench))
    # no hub_rf here: a sleep that is tried fails, with this line
    check(bench.log().count("MQTT rf_sleep:") - sleeps == (2 if allowed else 0), "remote/2/sleep and remote/sleep: each " + word)
    synced = lambda: bench.published(mark, BASE + "/inventory/index")  # noqa: E731
    check(bool(wait_for(synced) if allowed else synced()) == allowed, "sync " + word)


def command_channel(bench):
    """As user, <base>/cmd refuses what a user's token is refused on the WebSocket, and no more"""
    wrong = {}
    for action in sorted(WS_ALLOWED | WS_REFUSED):
        r = bench.request(BASE + "/cmd", {"action": action}) or {}
        forbidden = r.get("ok") is False and r.get("code") == 403 and "Admin access required" in r.get("error", "")
        if not r or forbidden != (action in WS_REFUSED):
            wrong[action] = r
    check(not wrong, "cmd: 403 for the admin actions only", wrong)


def settings_api(bench):
    path = os.path.join(bench.hub.data_dir, "mqtt.json")
    with open(path) as f:
        before = f.read()
    for value in ("root", "", "Admin", 1, None, True):
        code, r = bench.hub.http_post("/api/mqtt-save", {"commandRole": value, "port": 1})
        check(code == 400 and "commandRole" in r.get("error", ""), "commandRole %r: 400" % (value,), (code, r))
    with open(path) as f:
        check(f.read() == before, "nothing of it is stored")


def discovery(bench, admin, what):
    want = USER_ENTITIES | ADMIN_ENTITIES if admin else USER_ENTITIES
    check(wait_for(lambda: bench.entities() == want), what, sorted(bench.entities() ^ want))


def main():
    d = tempfile.mkdtemp(prefix="mqtt_role_")
    log_path = os.path.join(d, "hub.log")
    broker = MockBroker()
    with open(os.path.join(SAMPLE_CONFIG, "devices.json")) as f:
        devices = json.load(f)
    devices["devices"][0]["stateSource"] = "ha"  # else its reports are not taken
    old_file = {"enabled": True, "host": "127.0.0.1", "port": broker.port, "baseTopic": BASE, "clientId": "role-test"}
    try:
        with HubHarness(port=PORT, env={"HARMONY_MQTT_LIVE": "1"}, extra_data_files={"mqtt.json": old_file},
                        extra_config_files={"devices.json": devices}, log_path=log_path) as hub:
            assert broker.wait_hub_ready(0), "the Hub did not connect"
            bench = Bench(hub, broker, log_path)

            print("[-] A settings file of an older firmware: admin")
            st = bench.status()
            check(st.get("commandRole") == "admin" and "commandRole" not in st["config"], "mqtt-status says admin", st)
            user_topics(bench)
            admin_topics(bench, True, "red", 1, "on")
            r = bench.request(BASE + "/cmd", {"action": "sync"})
            check(r and r.get("ok") is True, "cmd sync works", r)
            discovery(bench, True, "every entity is announced")
            check(REFUSED not in bench.log(), "nothing is refused")

            print("[-] What a save refuses")
            settings_api(bench)

            print("[-] user, without a restart")
            bench.save(commandRole="user")
            st = bench.status()
            check(st.get("commandRole") == "user" and st["config"].get("commandRole") == "user", "mqtt-status says user", st)
            discovery(bench, False, "the entities that need admin are removed, the others stay")
            started = time.monotonic()
            user_topics(bench)
            check(REFUSED not in bench.log(), "none of these is refused")
            for seq in range(2, 5):
                admin_topics(bench, False, "green", seq, "off")
            warnings = bench.log().count(REFUSED)
            check(1 <= warnings <= 1 + (time.monotonic() - started) // 60, "one warning a minute at most", warnings)
            command_channel(bench)
            mark = broker.event_mark()
            bench.publish("homeassistant/status", "online")
            bench.handled()
            check(bench.published(mark, "homeassistant/select/role-test_activity/config", b"{"), "Home Assistant's birth message still works")
            discovery(bench, False, "and brings no admin entity back")

            print("[-] user: kept by another save and by a restart")
            mark = bench.save()
            check(wait_for(lambda: bench.published(mark, "homeassistant/select/role-test_activity/config", b"{")),
                  "an empty save announces the entities again (the app's Publish button)")
            check(bench.status()["commandRole"] == "user", "an empty save keeps it")
            mark = broker.event_mark()
            hub.restart()
            check(broker.wait_hub_ready(mark) and bench.status()["commandRole"] == "user", "a restart keeps it")

            print("[-] back to admin")
            bench.save(commandRole="admin")
            discovery(bench, True, "every entity is back")
            admin_topics(bench, True, "amber", 5, "off")

            print("[-] A stored value this firmware does not know: admin")

            def edit():
                with open(os.path.join(hub.data_dir, "mqtt.json"), "w") as f:
                    json.dump(dict(old_file, commandRole="operator"), f)
            mark = broker.event_mark()
            hub.restart(while_down=edit)
            check(broker.wait_hub_ready(mark) and bench.status()["commandRole"] == "admin", "admin", bench.status())
            bench.save(port=broker.port)
            check(bench.status()["commandRole"] == "admin", "and it does not block a save")
    finally:
        broker.close()
        shutil.rmtree(d, ignore_errors=True)
    print("mqtt command role: %s" % ("PASS" if not failed else "%d FAILED" % failed))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
