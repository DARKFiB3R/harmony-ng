#!/usr/bin/env python3
"""
POST /api/rf-mapping-copy (docs/API.md): copy one slot's button mappings, its remote settings, or
both, to another slot.
- copyMappings (default on) copies the map; to a slot without a screen (targetHasScreen false, or
  left out and hub_rf's status gives the slot has_screen false) the screen-only parts go:
  screen_buttons, favourites and their switches, the navigation keys, the gesture keys, the activity icons, the
  presses that open an app and the device pages
- copySettings copies remote_slot<from>_config.json with the target's slot number; a screenless
  target takes no settings: settings alone to it are refused (400), nothing written, no pending push
- a source without stored settings (an empty slot, a Companion) copies none: copiedSettings false
  and the target's own settings kept; settings alone from it are a 400
- a remote's groups and what it hides go with its map, but not to a remote without a screen
- nothing selected is a 400
The daemon runs with --dry-run on a private mock root (port 9248); a fake hub_rf status on 9249.
"""

import http.server
import json
import os
import sys
import threading

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hub_harness import HubHarness  # noqa: E402

PORT = 9248
RF_PORT = 9249
failures = []


class FakeRf(http.server.BaseHTTPRequestHandler):
    """GET /api/rf/status: slot 2 holds a Companion (no screen)"""

    def do_GET(self):
        body = json.dumps({"ok": True, "slots": [{"slot": 1, "active": True, "has_screen": True},
                                                 {"slot": 2, "active": True, "has_screen": False}]}).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *args):
        pass


def check(cond, name, detail=""):
    print("  %s %s%s" % ("PASS" if cond else "FAIL", name, "" if cond or not detail else ": " + detail))
    if not cond:
        failures.append(name)


LISTS = {"deviceGroups": [{"name": "Lights", "icon": "bulb_on.png", "devices": ["6"]}], "hiddenDevices": ["3"], "hiddenActivities": ["1"]}
MAP = {
    **LISTS,
    "activities": {
        "10": {
            "VolumeUp": {"type": "command", "action": "device_cmd", "deviceId": "1", "command": "VolumeUp"},
            "Tap": {"type": "command", "action": "device_cmd", "deviceId": "1", "command": "Mute"},
            "screen_buttons": [{"label": "Netflix", "deviceId": "1", "command": "Netflix"}],
            "favorites": [{"label": "Fav", "deviceId": "1", "command": "Play"}],
            "favoritesEnabled": True,
            "numpadDisabled": True,
            "numpadFirst": True,
            "startPage": "favorites",
            "startApp": "roon",
            "navKeys": {"up": "RockerUp", "select": "Ha1"},
            "Red": {"type": "open_app", "action": "open_app", "app": "roon", "confirm": True},
            "Green": {"type": "open_app", "action": "open_app", "app": "roon", "confirm": True, "longPressMs": 700,
                      "longPress": {"type": "help", "action": "help"},
                      "doublePress": {"type": "open_app", "app": "weather"}, "doublePressMs": 300},
            "Blue": {"type": "help", "action": "help", "longPress": {"action": "open_app", "app": "weather"},
                     "longPressMs": 700},
            "Info": {"longPress": {"action": "open_app", "app": "weather"}, "longPressMs": 700},
            "Yellow": {"type": "open_app", "action": "open_app", "app": "roon", "deviceId": "1", "command": "Mute",
                       "commandId": "7"},
            "Play": {"deviceId": "1", "command": "Play", "longPress": {"action": "open_app", "app": "weather"},
                     "longPressMs": 700},
        }
    },
    "layers": {"10": {"Red": {"action": "open_app", "app": "roon"}, "Info": {"action": "help"}}},
    "devices": {"1": {"Play": {"type": "command", "action": "device_cmd", "deviceId": "1", "command": "Play"}}},
}
SETTINGS = {"brightness": 4, "fontSize": "large", "numpadEnabled": False, "slot": 1}


def read(hub, name):
    p = os.path.join(hub.data_dir, name)
    if not os.path.exists(p):
        return None
    with open(p) as f:
        return json.load(f)


def reset(hub):
    for n in ("remote_slot2_map.json", "remote_slot2_config.json", "rf_sync_pending.flag",
              "rf_sync_pending_details.json"):
        p = os.path.join(hub.data_dir, n)
        if os.path.exists(p):
            os.remove(p)


def main():
    files = {"remote_slot1_map.json": json.dumps(MAP), "remote_slot1_config.json": json.dumps(SETTINGS)}
    with HubHarness(port=PORT, extra_data_files=files) as hub:
        st, r = hub.http_post("/api/rf-mapping-copy", {"from": 1, "to": 2, "copyMappings": False,
                                                       "copySettings": False})
        check(st == 400, "nothing selected: 400", str((st, r)))

        reset(hub)
        st, r = hub.http_post("/api/rf-mapping-copy", {"from": 1, "to": 2, "copyMappings": True,
                                                       "copySettings": True, "targetHasScreen": True})
        body = json.loads(r) if isinstance(r, (str, bytes)) else r
        m2, c2 = read(hub, "remote_slot2_map.json"), read(hub, "remote_slot2_config.json")
        check(st == 200 and body.get("copiedMappings") and body.get("copiedSettings")
              and not body.get("sanitizedForScreenless"), "both to a screen remote: 200, both copied", str(body))
        check(m2 == MAP, "the map copied whole", str(m2))
        check(c2 is not None and c2.get("slot") == 2 and c2.get("fontSize") == "large"
              and c2.get("numpadEnabled") is False, "the settings copied with slot 2", str(c2))
        check(os.path.exists(os.path.join(hub.data_dir, "rf_sync_pending.flag")), "slot 2 waits for a push")

        reset(hub)
        st, r = hub.http_post("/api/rf-mapping-copy", {"from": 1, "to": 2, "copyMappings": True,
                                                       "copySettings": True, "targetHasScreen": False})
        body = json.loads(r) if isinstance(r, (str, bytes)) else r
        m2, c2 = read(hub, "remote_slot2_map.json"), read(hub, "remote_slot2_config.json")
        a = (m2 or {}).get("activities", {}).get("10", {})
        check(st == 200 and body.get("copiedMappings") and not body.get("copiedSettings")
              and body.get("sanitizedForScreenless"), "both to a screenless remote: the map only", str(body))
        check("VolumeUp" in a and not any(k in a for k in ("screen_buttons", "favorites", "favoritesEnabled", "numpadFirst", "startPage", "startApp", "Tap", "navKeys"))
              and "devices" not in (m2 or {}), "its screen-only parts removed, the hard keys kept", str(m2))
        help_key = {"type": "help", "action": "help"}
        check("Red" not in a and "Info" not in a, "a key that only opened apps is gone, the fallback's shows", str(a))
        check(a.get("Green") == {"longPress": help_key, "longPressMs": 700}, "another press of such a key stays",
              str(a.get("Green")))
        check("Yellow" not in a, "so is one with the command it had before", str(a.get("Yellow")))
        check(a.get("Play") == {"deviceId": "1", "command": "Play"}, "a command without an action stays", str(a.get("Play")))
        check(a.get("Blue") == help_key, "a long press that opened an app goes, its key stays", str(a.get("Blue")))
        check((m2 or {}).get("layers") == {"10": {"Info": {"action": "help"}}}, "the same in a key layer",
              str((m2 or {}).get("layers")))
        check(m2 and not any(k in m2 for k in LISTS), "nor its groups and what it hides", str(m2))
        check(c2 is None, "no settings written for a screenless remote")

        reset(hub)
        st, r = hub.http_post("/api/rf-mapping-copy", {"from": 1, "to": 2, "copyMappings": False,
                                                       "copySettings": True, "targetHasScreen": False})
        check(st == 400, "settings alone to a screenless remote: 400", str((st, r)))
        check(read(hub, "remote_slot2_config.json") is None and read(hub, "remote_slot2_map.json") is None
              and not os.path.exists(os.path.join(hub.data_dir, "rf_sync_pending.flag")),
              "nothing written, no pending push")

        reset(hub)
        own = {"brightness": 1, "fontSize": "normal", "slot": 2}
        with open(os.path.join(hub.data_dir, "remote_slot2_config.json"), "w") as f:
            json.dump(own, f)
        st, r = hub.http_post("/api/rf-mapping-copy", {"from": 3, "to": 2, "copyMappings": True,
                                                       "copySettings": True, "targetHasScreen": True})
        body = json.loads(r) if isinstance(r, (str, bytes)) else r
        check(st == 200 and body.get("copiedMappings") and not body.get("copiedSettings"),
              "from a slot without settings: the map only", str(body))
        check(read(hub, "remote_slot2_config.json") == own, "the target keeps its own settings, no defaults",
              str(read(hub, "remote_slot2_config.json")))
        st, r = hub.http_post("/api/rf-mapping-copy", {"from": 3, "to": 2, "copyMappings": False,
                                                       "copySettings": True, "targetHasScreen": True})
        check(st == 400 and read(hub, "remote_slot2_config.json") == own,
              "settings alone from a slot without any: 400, nothing written", str((st, r)))

    rf = http.server.ThreadingHTTPServer(("127.0.0.1", RF_PORT), FakeRf)
    rf.daemon_threads = True
    threading.Thread(target=rf.serve_forever, daemon=True).start()
    with HubHarness(port=PORT, extra_data_files=files, env={"HARMONY_TEST_RF_PORT": str(RF_PORT)}) as hub:
        reset(hub)
        st, r = hub.http_post("/api/rf-mapping-copy", {"from": 1, "to": 2, "copyMappings": True,
                                                       "copySettings": True})
        body = json.loads(r) if isinstance(r, (str, bytes)) else r
        m2 = read(hub, "remote_slot2_map.json")
        check(st == 200 and body.get("copiedMappings") and not body.get("copiedSettings")
              and body.get("sanitizedForScreenless") and "devices" not in (m2 or {}),
              "no targetHasScreen: hub_rf's has_screen false makes slot 2 screenless", str(body))
        check(read(hub, "remote_slot2_config.json") is None, "no settings written for it")
    rf.shutdown()

    if failures:
        print("[-] test_rf_mapping_copy: %d FAILED" % len(failures))
        sys.exit(1)
    print("[+] test_rf_mapping_copy: all checks passed")


if __name__ == "__main__":
    main()
