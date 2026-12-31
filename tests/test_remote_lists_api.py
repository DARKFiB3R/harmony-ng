#!/usr/bin/env python3
"""
What the lists of a touchscreen remote show: deviceGroups, hiddenDevices and hiddenActivities of its map
(docs/API.md 7.6), saved with the rest of the map.
- a save of the map is due for that slot's remote and is read back as it is
- they bind nothing: a device or an activity in them can be deleted
- a deleted device leaves the groups and the hidden ones of every slot, an activity too, so a new one that is
  given its id is not in its place
- devices combined into one: the new device takes the first one's place in the groups, and is hidden only
  where all of them were, also when its id was left in a map by a deleted device
The daemon runs with --dry-run on a private mock root (port 9338).
"""

import json
import os
import shutil
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hub_harness import HubHarness, SAMPLE_CONFIG  # noqa: E402

PORT = 9338
failures = []


def check(cond, name, detail=""):
    print("  %s %s%s" % ("PASS" if cond else "FAIL", name, "" if cond or not detail else ": " + str(detail)))
    if not cond:
        failures.append(name)


def config_dir():
    d = tempfile.mkdtemp(prefix="remote_lists_")
    devs = [{"id": str(n), "name": "Lamp %d" % n, "type": "IR",
             "commands": [{"name": "PowerOn", "keyCode": "NEC:%d:0:1" % n}]} for n in range(1, 8)]
    acts = [{"id": str(n), "name": "Watch %d" % n, "startSequence": [], "stopSequence": []} for n in (1, 2)]
    for name, body in (("devices.json", {"devices": devs}), ("activities.json", {"activities": acts})):
        with open(os.path.join(d, name), "w") as f:
            json.dump(body, f)
    shutil.copy(os.path.join(SAMPLE_CONFIG, "settings.json"), os.path.join(d, "settings.json"))
    return d


def main():
    with HubHarness(port=PORT, config_dir=config_dir()) as hub:
        flag = os.path.join(hub.data_dir, "rf_sync_pending.flag")

        def group(name, *ids):
            return {"name": name, "icon": "bulb_on.png", "devices": list(ids)}

        def put(slot, groups, devices, activities):
            keys = {"activities": {"1": {"Play": {"deviceId": "7", "command": "PowerOn"}}}, "devices": {}}
            body = dict(keys, deviceGroups=groups, hiddenDevices=devices, hiddenActivities=activities)
            st, r = hub.http_post("/api/rf-mapping-save?slot=%d" % slot, body)
            return st == 200 and lists(slot) == (groups, devices, activities)

        def lists(slot):
            st, m = hub.http_get("/api/rf-mapping?slot=%d" % slot)
            return (m.get("deviceGroups"), m.get("hiddenDevices"), m.get("hiddenActivities")) if st == 200 else (st, m)

        check("device_groups" in hub.http_get("/api/status")[1].get("capabilities", []), "capability device_groups")
        check(put(1, [group("Lights", "6", "2"), group("Cinema", "3", "4")], ["1", "5"], ["2"]), "saved with the map", lists(1))
        with open(os.path.join(hub.data_dir, "rf_sync_pending_details.json")) as f:
            check(os.path.exists(flag) and json.load(f).get("slot") == 1, "due for that remote")
        check(put(2, [], ["6", "1"], ["1", "2"]), "another slot has its own", lists(2))

        st, r = hub.http_post("/api/device-delete", {"deviceId": "6"})
        check(st == 200 and lists(1) == ([group("Lights", "2"), group("Cinema", "3", "4")], ["1", "5"], ["2"])
              and lists(2)[1] == ["1"], "a deleted device leaves the lists of every slot", (st, r, lists(1), lists(2)))
        st, r = hub.http_post("/api/device-save", {"name": "New", "type": "IR"})
        check(st == 200 and r.get("deviceId") == "6" and lists(1)[0][0]["devices"] == ["2"],
              "a new device with its id is in no group", (st, r, lists(1)))
        st, r = hub.http_post("/api/activity-delete", {"id": "2"})
        check(st == 200 and lists(1)[2] == [] and lists(2)[2] == ["1"], "a deleted activity too", (st, r, lists(1), lists(2)))

        # 1 is in no group, 4 in the second, 2 in the first; hidden: 1 alone in slot 1, all three in slot 2
        # 8, the id the new device gets, is still in slot 1's map: left by a device that is gone
        check(put(2, [], ["1", "2", "4", "5"], []), "slot 2 hides all three", lists(2))
        check(put(1, [group("Lights", "2"), group("Cinema", "8", "3", "4")], ["1", "5", "8"], []), "slot 1 has an old id", lists(1))
        st, r = hub.http_post("/api/devices/combine", {"sources": ["1", "4", "2"], "name": "One"})
        new = (r or {}).get("id") or (r or {}).get("deviceId")
        check(new == "8", "the new device has that id", (st, r))
        check(st == 200 and lists(1)[0] == [group("Lights", new), group("Cinema", "3")],
              "combined: the new device in the first group that had one", (st, r, lists(1)))
        check(lists(1)[1] == ["5"] and lists(2)[1] == ["5", new], "hidden only where all were", (lists(1), lists(2)))
    if failures:
        print("[-] test_remote_lists_api: %d failed: %s" % (len(failures), ", ".join(failures)))
        return 1
    print("[+] test_remote_lists_api: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
