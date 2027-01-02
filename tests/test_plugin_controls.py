#!/usr/bin/env python3
"""Sliders and selects of a plugin device (docs/PLUGINS.md "Sliders and selects", #1246), on the
daemon with the plugin's side of the socket played here:
 - a slider's value reaches the plugin in its own unit on the nearest step, a select's as "option",
   each once as a tap, also from a held key
 - a slider marked with "by" takes a step, which the plugin gets as "by"; the Hub does no sum
 - a value the manifest does not allow, or none, is refused and nothing is sent
 - the manifest counts, not a "range" an older version stored on the device
 - plain commands of the same plugin work as before
 - a command made from the manifest gets none of a control's fields, a plain one its range
 - an MQTT payload is the value of a slider or select, also a fraction or a text
 - GET /api/devices and /api/inventory show the fields of the manifest, and a save of what they
   gave stores none of them
 - a save refuses only a value of the wrong kind and keeps the others, also while the plugin is not
   installed; Test Live checks against the manifest
"""
import json
import os
import shutil
import socket
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hub_harness import HubHarness, PLUGIN_RUN_DIR  # noqa: E402
from mock_mqtt import MockBroker, MockClient  # noqa: E402

PORT = 9643
MQTT_BASE = "harmony/controls"
PID = "test-aircon"
MODES = ["Auto", "Heat", "Cool"]
failures = []


def check(cond, name, detail=""):
    print("  [%s] %s%s" % ("PASS" if cond else "FAIL", name, (" (" + str(detail) + ")") if detail and not cond else ""))
    if not cond:
        failures.append(name)


def code(name):
    return "PLUGIN:%s:%s" % (PID, name)


def manifest(modes):
    return {"id": PID, "version": "1.0.0", "entrypoint": "bin/drv", "device_definition": {
        "display_name": "Test aircon", "default_commands": [
            {"name": "Power", "keyCode": code("Power")},
            {"name": "Level", "keyCode": code("Level"), "range": [0, 10]},
            {"name": "Temperature", "kind": "slider", "range": [16, 30], "step": 0.5, "unit": "°C",
             "by": True},
            {"name": "Volume", "keyCode": code("Volume"), "kind": "slider", "stateField": "volume", "range": [0, 100]},
            {"name": "Mode", "keyCode": code("Mode"), "kind": "select", "stateField": "mode", "options": modes},
            {"name": "White", "kind": "slider", "stateField": "color_temp", "range": [2000, 6535]},
            {"name": "Colour", "kind": "slider", "stateField": "hue"}]}}


class PluginSide:
    """Records every datagram the Hub sends to the plugin."""

    def __init__(self):
        os.makedirs(PLUGIN_RUN_DIR, exist_ok=True)
        self.path = os.path.join(PLUGIN_RUN_DIR, PID + ".sock")
        self.got = []
        self.stop = threading.Event()
        self.thread = threading.Thread(target=self._run, daemon=True)
        self.thread.start()

    def _run(self):
        sock = None
        while not self.stop.is_set():
            if sock is None or not os.path.exists(self.path):
                if sock:
                    sock.close()
                sock = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
                sock.bind(self.path)
                sock.settimeout(0.05)
            try:
                message = json.loads(sock.recv(8192).decode("utf-8"))
            except socket.timeout:
                continue
            self.got.append(message)  # after the wait: take() may have replaced the list meanwhile
        sock.close()
        if os.path.exists(self.path):
            os.unlink(self.path)

    def take(self, count, timeout=5.0):
        """The datagrams since the last call, as (command, action, value, option): waits for count of
        them, and a moment more for one that should not come."""
        end = time.time() + timeout
        while len(self.got) < count and time.time() < end:
            time.sleep(0.02)
        time.sleep(0.2)
        got, self.got = self.got, []
        return [(m.get("command"), m.get("action"), m.get("value"), m.get("option")) for m in got]

    def close(self):
        self.stop.set()
        self.thread.join()


def plugin_dir(hub):
    return os.path.join(hub.data_dir, "plugins", PID)


def install(hub, modes):
    folder = os.path.join(plugin_dir(hub), "bin")
    os.makedirs(folder, exist_ok=True)
    with open(os.path.join(plugin_dir(hub), "manifest.json"), "w", encoding="utf-8") as f:
        json.dump(manifest(modes), f)
    program = os.path.join(folder, "drv")
    with open(program, "w") as f:
        f.write("#!/bin/sh\nexec sleep 300\n")
    os.chmod(program, 0o755)


def wait_for_plugin(hub, plugin, dev):
    """The Hub removes the socket when it starts the plugin: waits until a plain command arrives."""
    end = time.time() + 10
    while time.time() < end:
        hub.http_post("/api/ir-send", {"deviceId": dev, "command": "Power"})
        if plugin.take(1, timeout=0.3):
            return
    raise RuntimeError("the plugin's socket gets nothing")


def test_sends(hub, plugin, dev):
    def send(command, **fields):
        return hub.http_post("/api/ir-send", dict(fields, deviceId=dev, command=command))

    def sent(name, want, command, **fields):
        st, res = send(command, **fields)
        got = plugin.take(1)
        check(st == 200 and got == [want], name, (st, res, got))

    def refused(name, text, command, **fields):
        st, res = send(command, **fields)
        got = plugin.take(0)
        check(st == 400 and text in str(res) and got == [], name, (st, res, got))

    print("[-] what the plugin receives")
    sent("a slider's value goes to the nearest step", ("Temperature", "tap", 21.5, None), "Temperature", value=21.3)
    sent("no rounding error on the way", ("Temperature", "tap", 29.5, None), "Temperature", value=29.5)
    sent("the manifest's range counts, not the one stored on the device", ("Temperature", "tap", 30, None),
         "Temperature", value=30)
    sent("a percentage is a whole number", ("Volume", "tap", 35, None), "Volume", value=35.4)
    sent("a select's text is the option", ("Mode", "tap", 0, "Cool"), "Mode", value="Cool")
    sent("a light's white goes in kelvin", ("White", "tap", 2700, None), "White", value=2700.4)
    sent("a light's colour goes in degrees", ("Colour", "tap", 240, None), "Colour", value=240)
    sent("a remote's key brings its value", ("Temperature", "tap", 22.5, None), "Temperature", value=22.5,
         origin="remote", slot=1, action="press")
    sent("a renamed command keeps its control", ("Mode", "tap", 0, "Heat"), "Betriebsart", value="Heat")

    print("[-] what is refused")
    refused("above the range", "value out of range", "Temperature", value=30.5)
    refused("warmer than the light's white", "value out of range", "White", value=1999)
    refused("more than the whole colour wheel", "value out of range", "Colour", value=361)
    refused("a slider with a text", "value out of range", "Temperature", value="warm")
    refused("a slider without a value", "value required", "Temperature")
    refused("an unknown option", "value out of range", "Mode", value="Dry")
    refused("a select with a number", "value out of range", "Mode", value=1)
    refused("a select without a value", "value required", "Mode")

    print("[-] a held key, and values in a burst")
    for action in ("press", "repeat", "repeat", "release"):
        send("Temperature", action=action, value=20, live=True)
    got = plugin.take(1)
    check(got == [("Temperature", "tap", 20, None)], "a held key sends once", got)
    for value in (17, 18, 19):
        send("Temperature", value=value, live=True)
    got = plugin.take(3)
    check([g[2] for g in got] == [17, 18, 19], "values right after each other all arrive", got)

    print("[-] plain commands work as before")
    sent("a plain command", ("Power", "tap", 0, None), "Power")
    sent("a plain command with an integer", ("Power", "tap", 3, None), "Power", value=3)
    refused("a plain command with a fraction", "integer", "Power", value=1.5)
    sent("a plain command with a range", ("Level", "tap", 5, None), "Level", value=5)
    refused("a plain command outside its range", "value out of range", "Level", value=11)
    refused("a plain command with a range and no value", "value required (the command has a range)", "Level")

    print("[-] over the WebSocket")
    ws = hub.ws()
    for command, value, want in (("Temperature", 21.5, 200), ("Temperature", 40, 400), ("Mode", "Auto", 200)):
        ws.send_json({"action": "send_command", "msgId": 7, "deviceId": dev, "command": command, "value": value})
        reply, end = None, time.time() + 5.0
        while time.time() < end and not (isinstance(reply, dict) and reply.get("msgId") == 7):
            reply = ws.recv_json(timeout=1.0)
        check(isinstance(reply, dict) and reply.get("ok") is (want == 200) and reply.get("code", want) == want,
              "%s %s: %d" % (command, value, want), reply)
    ws.close()
    got = plugin.take(2)
    check(got == [("Temperature", "tap", 21.5, None), ("Mode", "tap", 0, "Auto")], "both good values arrived", got)


def test_steps(hub, plugin, dev):
    """A key that changes a slider by a step: the plugin gets "by" and adds it itself."""
    print("[-] a slider changed by a step")

    def send(command, **fields):
        return hub.http_post("/api/ir-send", dict(fields, deviceId=dev, command=command))

    def take(count):
        """(command, action, value, by) of the datagrams"""
        end = time.time() + 5.0
        while len(plugin.got) < count and time.time() < end:
            time.sleep(0.02)
        time.sleep(0.2)
        got, plugin.got = plugin.got, []
        return [(m.get("command"), m.get("action"), m.get("value"), m.get("by")) for m in got]

    for by, want in ((0.5, 0.5), (-1, -1), (1.3, 1.5), (-0.1, -0.5)):
        st, res = send("Temperature", by=by)
        got = take(1)
        check(st == 200 and got == [("Temperature", "tap", 0, want)], "by %s arrives as %s" % (by, want), (st, res, got))
    st, res = send("Temperature", value=21)
    got = take(1)
    check(st == 200 and got == [("Temperature", "tap", 21, None)], "a value brings no by", (st, res, got))

    for name, text, command, fields in (
            ("0", "by out of range", "Temperature", {"by": 0}),
            ("a text", "by out of range", "Temperature", {"by": "1"}),
            ("a value too", "by out of range", "Temperature", {"by": 1, "value": 20}),
            ("a slider without the mark", "cannot be changed by a step", "Volume", {"by": 5}),
            ("a select", "cannot be changed by a step", "Mode", {"by": 1})):
        st, res = send(command, **fields)
        got = take(0)
        check(st == 400 and text in str(res) and got == [], "refused: " + name, (st, res, got))

    for action in ("press", "repeat", "repeat", "release"):
        send("Temperature", action=action, by=0.5, live=True)
    got = take(1)
    check(got == [("Temperature", "tap", 0, 0.5)], "a held key changes it once", got)
    time.sleep(0.2)
    for by in (0.5, 0.5, -0.5):
        send("Temperature", by=by, live=True)
    got = take(2)
    # how close the first two are depends on the machine: the 90 ms filter may let both through
    check([g[3] for g in got] in ([0.5, -0.5], [0.5, 0.5, -0.5]), "+ and - of one slider are two keys", got)

    ws = hub.ws()
    ws.send_json({"action": "send_command", "msgId": 8, "deviceId": dev, "command": "Temperature", "by": 2})
    got = take(1)
    check(got == [("Temperature", "tap", 0, 2)], "over the WebSocket", got)
    ws.close()

    def save(command, **fields):
        binding = dict(fields, action="device_cmd", deviceId=dev, command=command)
        return hub.http_post("/api/rf-mapping-save?slot=1", {"activities": {"-1": {"VolumeUp": binding}}})

    for command in ("Temperature", "Volume"):
        st, res = save(command, by=1)
        check(st == 200, "a save does not ask for the mark: " + command, (st, res))
    for name, command, fields in (("0", "Temperature", {"by": 0}), ("a value too", "Temperature", {"by": 1, "value": 20}),
                                  ("a select", "Mode", {"by": 1})):
        st, res = save(command, **fields)
        check(st == 400, "a save refuses " + name, (st, res))


def step(dev, command, value):
    return {"type": "Command", "deviceId": dev, "command": command, "value": value}


def save_activity(hub, steps):
    return hub.http_post("/api/activity-save", {"id": "61", "name": "Cool down", "deviceIds": [],
                                                "startSequence": steps, "stopSequence": []})


def saved_values(hub):
    st, res = hub.http_get("/api/activities")
    acts = res.get("activities") if isinstance(res, dict) else res
    for act in acts or []:
        if str(act.get("id")) == "61":
            return [s.get("value") for s in act.get("startSequence") or []]
    return None


def save_key(hub, dev, command, value):
    binding = {"action": "device_cmd", "deviceId": dev, "command": command, "value": value}
    return hub.http_post("/api/rf-mapping-save?slot=1", {"activities": {"-1": {"VolumeUp": binding}}})


def test_saves(hub, plugin, dev):
    print("[-] saves")
    st, res = save_activity(hub, [step(dev, "Temperature", 21.5), step(dev, "Mode", "Cool"), step(dev, "Power", 3)])
    check(st == 200 and saved_values(hub) == [21.5, "Cool", None],
          "an activity keeps the values of a slider and a select, not of a button", (st, res, saved_values(hub)))
    st, res = hub.http_post("/api/activity", {"activity": "61"})
    got = plugin.take(3, timeout=15.0)
    check(got[:2] == [("Temperature", "tap", 21.5, None), ("Mode", "tap", 0, "Cool")], "its steps send them", (st, res, got))
    hub.http_post("/api/activity", {"activity": "-1"})

    for command, value in (("Temperature", 99), ("Mode", "Dry")):
        st, res = save_key(hub, dev, command, value)
        check(st == 200, "a key keeps a value an update may have dropped: %s %s" % (command, value), (st, res))
    for command, value in (("Temperature", "warm"), ("Mode", 5), ("Mode", "<b>")):
        st, res = save_key(hub, dev, command, value)
        check(st == 400 and "value out of range" in str(res), "a value of the wrong kind is refused: %s %s" % (command, value),
              (st, res))
        st, res = save_activity(hub, [step(dev, command, value)])
        check(st == 400 and "startSequence[0]" in str(res), "in an activity too: %s %s" % (command, value), (st, res))

    plugin.take(0)
    st, res = hub.http_post("/api/activity-test-sequence", {"steps": [step(dev, "Mode", "Dry")]})
    got = plugin.take(0)
    check(st == 400 and "value out of range" in str(res) and got == [], "Test Live checks the manifest", (st, res, got))


def test_mqtt(hub, plugin, dev):
    print("[-] over MQTT")
    broker = MockBroker()
    mark = broker.event_mark()
    config = {"enabled": True, "host": "127.0.0.1", "port": broker.port, "baseTopic": MQTT_BASE, "haDiscovery": False}
    st, res = hub.http_post("/api/mqtt-save", config)
    check(st == 200 and broker.wait_hub_ready(mark), "the Hub is on the broker", (st, res))
    client = MockClient("127.0.0.1", broker.port, "controls")

    def published(command, payload, count):
        client.publish("%s/command/%s/%s" % (MQTT_BASE, dev, command), payload, qos=1)
        return plugin.take(count, timeout=5.0 if count else 0.6)

    for command, payload, want in (
            ("Temperature", "21.5", ("Temperature", "tap", 21.5, None)),
            ("Temperature", "21.3", ("Temperature", "tap", 21.5, None)),
            ("Temperature", "22", ("Temperature", "tap", 22, None)),
            ("White", "4000", ("White", "tap", 4000, None)),
            ("Colour", "120", ("Colour", "tap", 120, None)),
            ("Mode", "Cool", ("Mode", "tap", 0, "Cool")),
            ("Mode", '"Heat"', ("Mode", "tap", 0, "Heat")),
            ("Betriebsart", "Auto", ("Mode", "tap", 0, "Auto")),
            ("Level", "7", ("Level", "tap", 7, None)),
            ("Power", "PRESS", ("Power", "tap", 0, None))):
        got = published(command, payload, 1)
        check(got == [want], "%s with the payload %s" % (command, payload), got)
    for command, payload in (("Temperature", "30.5"), ("Temperature", "warm"), ("Temperature", "21.5 C"),
                             ("Temperature", ""), ("Mode", "Dry"), ("Mode", "")):
        got = published(command, payload, 0)
        check(got == [], "%s with the payload '%s' sends nothing" % (command, payload), got)

    client.publish(MQTT_BASE + "/cmd", json.dumps({"id": "1", "action": "send_command", "deviceId": dev,
                                                   "command": "Temperature", "value": 23.5}), qos=1)
    got = plugin.take(1)
    check(got == [("Temperature", "tap", 23.5, None)], "send_command on the topic cmd", got)
    client.close()
    hub.http_post("/api/mqtt-save", dict(config, enabled=False))
    broker.close()


CONTROL_FIELDS = {"kind", "stateField", "range", "step", "unit", "options", "by"}


def stored_devices(hub):
    """The devices of the file: an answer of the Hub adds fields"""
    with open(os.path.join(hub.data_dir, "config", "devices.json"), encoding="utf-8") as f:
        return json.load(f)["devices"]


def commands_of(devices, dev):
    return next((d["commands"] for d in devices if str(d["id"]) == dev), [])


def control_fields(commands):
    """{command name: its control fields}"""
    return {c["name"]: {k: v for k, v in c.items() if k in CONTROL_FIELDS} for c in commands}


def test_not_copied(hub):
    """Every way the Hub makes a device command from the manifest. Returns the combined device."""
    print("[-] commands made from the manifest")
    names = ["Power", "Level", "Temperature", "Volume", "Mode", "White", "Colour"]

    def is_clean(dev):
        got = control_fields(commands_of(stored_devices(hub), dev))
        check(got == dict({n: {} for n in names}, Level={"range": [0, 10]}), "only the plain command has a range", got)

    def new_device(name, **fields):
        st, res = hub.http_post("/api/device-save", dict(fields, name=name))
        dev = str(res.get("deviceId")) if isinstance(res, dict) else ""
        check(st == 200 and dev, name + " saved", (st, res))
        return dev

    plugin = {"type": "plugin:" + PID, "plugin": PID, "config": {"host": "192.0.2.91"}}
    is_clean(new_device("Without commands", **plugin))
    combined = new_device("Combined", type="combined", transports=["plugin"], plugins={PID: {"host": "192.0.2.92"}})
    is_clean(combined)
    bare = [{"name": n, "keyCode": code(n), "raw": code(n)} for n in names]
    is_clean(new_device("With bare commands", commands=bare, **plugin))

    dev = new_device("One by one", commands=bare[:1], **plugin)
    for name in names[1:]:
        st, res = hub.http_post("/api/command-save", {"deviceId": dev, "name": name, "raw": code(name), "mode": "plugin"})
        check(st == 200, "command-save " + name, (st, res))
    is_clean(dev)
    return combined


def listed(hub, path="/api/devices"):
    st, res = hub.http_get(path)
    return res.get("devices", []) if st == 200 and isinstance(res, dict) else []


def test_read(hub, dev, combined):
    """The fields of the manifest in the answers, and what a save of an answer stores."""
    print("[-] fields in the device list")
    entries = manifest(MODES)["device_definition"]["default_commands"]
    want = control_fields(entries)
    for path in ("/api/devices", "/api/inventory"):
        got = control_fields(commands_of(listed(hub, path), combined))
        check(got == want, path + ": the fields the manifest has", got)
    # Temperature of this device has the stored range [16, 20], "Betriebsart" the keyCode of Mode
    got = control_fields(commands_of(listed(hub), dev))
    check(got == dict(want, Betriebsart=want["Mode"]), "the manifest's range, not a stored one; a renamed command", got)

    before = stored_devices(hub)
    others = [d for d in listed(hub) if str(d["id"]) not in (dev, combined)]
    check(all(c.keys().isdisjoint({"kind", "options"}) for d in others if d.get("plugin") != PID for c in d.get("commands", [])
              if isinstance(c, dict)), "devices without the plugin get nothing")

    # a client sends back what it got: a whole device, one command, several commands
    device = next(d for d in listed(hub) if str(d["id"]) == combined)
    commands = {c["name"]: c for c in device["commands"]}
    temperature = dict(commands["Temperature"], range=[16.5, 30])
    st, res = hub.http_post("/api/device-save", dict(device, deviceId=combined))
    check(st == 200, "device-save takes it", (st, res))
    st, res = hub.http_post("/api/command-save", dict(temperature, deviceId=combined, mode="plugin"))
    check(st == 200, "command-save takes it, also a range with a fraction", (st, res))
    st, res = hub.http_post("/api/commands-batch", {"deviceId": combined, "commands": [temperature, commands["Mode"]]})
    check(st == 200, "commands-batch takes it", (st, res))
    after = commands_of(stored_devices(hub), combined)
    check(after == commands_of(before, combined), "and the device is stored as before", after)

    # with a password to hide the answer is made from a copy
    st, res = hub.http_post("/api/device-save", {"name": "With password", "type": "HTTP", "ip": "192.0.2.93",
                                                 "httpAuthType": "basic", "httpUser": "u",
                                                 "httpPassword": "hidden-pw", "commands": []})
    check(st == 200, "device with a password saved", (st, res))
    devices = listed(hub)
    check(control_fields(commands_of(devices, combined)) == want and "hidden-pw" not in json.dumps(devices)
          and any(d.get("hasHttpPassword") for d in devices), "the fields are there and the password is hidden")


def test_plugin_down(hub, dev):
    print("[-] while nothing listens on the plugin's socket")
    st, res = hub.http_post("/api/ir-send", {"deviceId": dev, "command": "Temperature", "value": 21.5})
    check(isinstance(res, dict) and res.get("ok") is False and "integer" not in str(res),
          "the answer does not blame the good value", (st, res))
    st, res = hub.http_post("/api/ir-send", {"deviceId": dev, "command": "Power", "value": 21.5})
    check(st == 400 and "value must be an integer" in str(res), "a button's value is still refused", (st, res))


def test_not_installed(hub, dev):
    print("[-] while the plugin is not installed")
    st, res = save_activity(hub, [step(dev, "Temperature", 21.5), step(dev, "Mode", "Cool")])
    check(st == 200 and saved_values(hub) == [21.5, "Cool"], "a save keeps both kinds of value", (st, res, saved_values(hub)))
    for by, want in ((1, 200), (0, 400)):
        binding = {"action": "device_cmd", "deviceId": dev, "command": "Temperature", "by": by}
        st, res = hub.http_post("/api/rf-mapping-save?slot=1", {"activities": {"-1": {"VolumeUp": binding}}})
        check(st == want, "a save with by %s: %d" % (by, want), (st, res))
    st, res = save_key(hub, dev, "Mode", "<b>")
    check(st == 400, "a text no select can have is still refused", (st, res))
    got = control_fields(commands_of(listed(hub), dev))
    check(not any("kind" in fields or "options" in fields for fields in got.values()), "the device list has no fields", got)


def main():
    log = os.path.join(os.environ.get("TMPDIR", "/tmp"), "test_plugin_controls_%d.log" % os.getpid())
    with HubHarness(port=PORT, log_path=log, dry_run=False) as hub:
        hub.restart(while_down=lambda: install(hub, MODES))
        # PluginSide plays the plugin: stopped, so that the Hub's 10 s watchdog does not try to start
        # it. Each try removes the plugin's socket, and a command right after it was lost.
        st, res = hub.http_post("/api/plugins/action", {"id": PID, "action": "stop"})
        check(st == 200, "the Hub leaves the plugin stopped", (st, res))
        plugin = PluginSide()
        try:
            st, res = hub.http_get("/api/status")
            check(st == 200 and "plugin_controls" in res.get("capabilities", []), "capability plugin_controls", res)
            check("plugin_value_by" in res.get("capabilities", []), "capability plugin_value_by", res)
            st, res = hub.http_post("/ir/new-device", {
                "name": "Aircon", "type": "plugin:" + PID, "plugin": PID, "config": json.dumps({"host": "192.0.2.90"}),
                "commands": json.dumps([
                    {"name": "Power", "keyCode": code("Power")},
                    {"name": "Level", "keyCode": code("Level"), "range": [0, 10]},
                    {"name": "Temperature", "keyCode": code("Temperature"), "range": [16, 20]},
                    {"name": "Volume", "keyCode": code("Volume")},
                    {"name": "Mode", "keyCode": code("Mode")},
                    {"name": "White", "keyCode": code("White")},
                    {"name": "Colour", "keyCode": code("Colour")},
                    {"name": "Betriebsart", "keyCode": code("Mode")}])})
            dev = str(res.get("deviceId") or res.get("id")) if isinstance(res, dict) else ""
            check(st == 200 and dev, "device saved", (st, res))
            wait_for_plugin(hub, plugin, dev)
            test_sends(hub, plugin, dev)
            test_steps(hub, plugin, dev)
            test_saves(hub, plugin, dev)
            test_mqtt(hub, plugin, dev)
            combined = test_not_copied(hub)
            test_read(hub, dev, combined)

            hub.restart(while_down=lambda: install(hub, ["Auto", "Heat"]))
            plugin.take(0)
            st, res = hub.http_post("/api/ir-send", {"deviceId": dev, "command": "Mode", "value": "Cool"})
            check(st == 400 and plugin.take(0) == [], "an option an update dropped is not sent", (st, res))
            got = control_fields(commands_of(listed(hub), dev))["Mode"].get("options")
            check(got == ["Auto", "Heat"], "the device list follows the update", got)

            plugin.close()
            test_plugin_down(hub, dev)

            hub.restart(while_down=lambda: shutil.rmtree(plugin_dir(hub)))
            test_not_installed(hub, dev)
        finally:
            plugin.close()
    if failures:
        print("[-] test_plugin_controls: %d failed, log: %s" % (len(failures), log))
        return 1
    os.unlink(log)
    print("[+] test_plugin_controls: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
