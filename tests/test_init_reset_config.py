#!/usr/bin/env python3
"""init.sh resets the configuration a mark asks for (docs/API.md 1.10, reset_config).

The block of payload/scripts/init.sh runs with sh on a temporary root with a file of every kind:
the configuration goes, the programs, the Hub's id and the remotes' slots stay, the network stays
or goes as the mark says, and the mark goes last, only when everything could be deleted.
"""

from __future__ import annotations

import os
import pathlib
import re
import subprocess
import tempfile
import unittest

INIT = pathlib.Path(__file__).resolve().parent.parent / "payload" / "scripts" / "init.sh"

GONE = """config/devices.json config/activities.json config/settings.json config/users.json config/tokens.json
config/tokens.json.bad config/oidc.json config/ha_bridge.json config/log_level sequences.json mqtt.json
webui_auth.conf backup_gist.json remote_slot1_map.json remote_slot6_map.json bt_remote_map.json
web_remote_layouts.json custom_icons/custom_a.png custom_icons_registry.json plugin-data/tv/token
bt/usb1/btstack_keys.tlv btstack_keys.tlv bt_host_profiles bt_settings.json learned_ir.json""".split()
KEPT = """bin/hub_daemon plugins/tv/plugin.json hub_id rf_slot_map.txt VERSION update_channel
config/cmn_crt_authorities.csv""".split()


class InitResetConfig(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = pathlib.Path(tmp.name)
        self.data = self.root / "data" / "harmony"
        for name in GONE + KEPT + ["ethernet.conf"]:
            path = self.data / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text("old\n")
        (self.data / "config_version").write_text("255 7\n")
        (self.root / "etc").mkdir()
        self.wpa = self.root / "etc" / "wpa_supplicant.conf"
        self.wpa.write_text("network={\n  ssid=\"Home\"\n  psk=\"secret\"\n}\n")
        (self.root / "etc" / "wpa_supplicant.ath0.conf").write_text("secret\n")
        self.stub = self.root / "stub"
        self.stub.mkdir()
        self.command("killall", "exit 0")
        text = INIT.read_text()
        block = text[text.index("RESET_MARK="): text.index('echo "$$" > /tmp/harmony_watchdog.pid')]
        block = re.sub(r"(?<![\w/.-])/(data|etc)/", lambda m: f"{self.root}{m.group(0)}", block)
        self.script = self.root / "block.sh"
        self.script.write_text(f"sync_fs() {{ :; }}\nLOG={self.root}/log\nSWITCH_UNFINISHED=$1\n{block}")

    def command(self, name, body):
        (self.stub / name).write_text(f"#!/bin/sh\n{body}\n")
        (self.stub / name).chmod(0o755)

    def run_block(self, mark=None, unfinished=""):
        if mark is not None:
            (self.data / "reset_config").write_text(mark)
        res = subprocess.run(["sh", str(self.script), unfinished], capture_output=True, text=True, timeout=30,
                             env=dict(os.environ, PATH=f"{self.stub}:/usr/bin:/bin"))
        self.assertEqual(res.returncode, 0, res.stderr)

    def left(self, names):
        return [n for n in names if (self.data / n).exists()]

    def test_keeps_the_network(self):
        self.run_block("keep_network=1\n")
        self.assertEqual(self.left(GONE), [])
        self.assertEqual(self.left(KEPT), KEPT)
        self.assertIn("Home", self.wpa.read_text())
        self.assertTrue((self.data / "ethernet.conf").exists())
        self.assertEqual((self.data / "config_version").read_text(), "1 7\n")
        self.assertFalse((self.data / "reset_config").exists())

    def test_deletes_the_network(self):
        self.run_block("keep_network=0\n")
        self.assertEqual(self.left(GONE + ["ethernet.conf", "reset_config"]), [])
        self.assertNotIn("network=", self.wpa.read_text())
        self.assertFalse((self.root / "etc" / "wpa_supplicant.ath0.conf").exists())

    def test_nothing_without_a_mark_or_on_a_half_installed_update(self):
        self.run_block()
        self.assertEqual(self.left(GONE), GONE)
        self.run_block("keep_network=0\n", unfinished="1")
        self.assertEqual(self.left(GONE + ["reset_config"]), GONE + ["reset_config"])

    def test_a_failure_keeps_the_mark(self):
        self.command("rm", "case \"$*\" in *-rf*) exit 1 ;; esac\nexec /bin/rm \"$@\"")
        self.run_block("keep_network=1\n")
        self.assertTrue((self.data / "reset_config").exists())


if __name__ == "__main__":
    unittest.main()
