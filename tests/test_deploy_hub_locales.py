#!/usr/bin/env python3
"""build/deploy_hub.py deploy_locales: the web UI's language packs on an install from a PC. What an
SSH connection would run on the Hub runs in a local sh, on a temporary folder; no network."""

from __future__ import annotations

import json
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

REPO_DIR = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_DIR / "build"))
import deploy_hub  # noqa: E402


class DeployLocales(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = pathlib.Path(tmp.name)
        self.hub = root / "harmony" / "locales"
        self.hub.parent.mkdir()
        p = patch.object(deploy_hub, "LOCALES_ROOT", str(self.hub))
        p.start()
        self.addCleanup(p.stop)
        self.d = deploy_hub.HubDeployer(hub_host="hub.invalid", ssh_key="/nonexistent")
        self.d.locales_dir = root / "local"
        self.d.locales_dir.mkdir()
        self.d.run_ssh = lambda cmd: subprocess.run(["sh", "-c", cmd], capture_output=True, text=True)
        self.d.upload = lambda src, stage, dst: bool(shutil.copy(src, stage))
        for code in ("de", "fr"):
            (self.d.locales_dir / f"{code}.json.gz").write_text(f"new {code}")
        (self.d.locales_dir / "index.json").write_text(json.dumps({"keysHash": "0123456789ab", "locales": {
            c: {"file": f"{c}.json.gz", "size": 6, "sha256": c * 32} for c in ("de", "fr")}}))

    def files(self):
        return sorted(p.name for p in self.hub.iterdir()) if self.hub.exists() else None

    def test_a_hub_that_never_had_any_gets_all(self):
        self.d.deploy_locales()
        self.assertEqual(self.files(), ["de.json.gz", "de.meta", "fr.json.gz", "fr.meta"])
        self.assertEqual((self.hub / "de.meta").read_text(), "0123456789ab\n" + "de" * 32 + "\n6\n")

    def test_only_the_installed_ones_are_refreshed(self):
        self.hub.mkdir()
        self.d.deploy_locales()
        self.assertEqual(self.files(), [], "all were removed: none comes back")
        (self.hub / "fr.json.gz").write_text("old fr")
        self.d.deploy_locales()
        self.assertEqual(self.files(), ["fr.json.gz", "fr.meta"])
        self.assertEqual((self.hub / "fr.json.gz").read_text(), "new fr")

    def test_no_room_or_no_packs(self):
        with patch.object(deploy_hub, "LOCALES_SPARE_KB", 10**12):
            self.d.deploy_locales()
        (self.d.locales_dir / "index.json").unlink()
        self.d.deploy_locales()
        self.assertIsNone(self.files())
        self.assertEqual(self.d.deploy_failures, [])


if __name__ == "__main__":
    unittest.main()
