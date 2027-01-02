#!/usr/bin/env python3
"""The IR protocol table hub_daemon and hub_rf map (ir_tables_mmap.h) reaches a Hub on every way:
in scripts/ of both archives of publish_ota.py and of the release bundle, which every update.sh
installs into /data/harmony, and through deploy_hub.py. Without it most infrared codes are not sent."""
import contextlib
import io
import pathlib
import re
import sys
import tarfile
import tempfile
import unittest
from unittest import mock

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path[:0] = [str(REPO_ROOT / "scripts"), str(REPO_ROOT / "build")]
import deploy_hub  # noqa: E402
import publish_ota  # noqa: E402

NAME = "ir_protocols.bin"


class IrTablePackaging(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = pathlib.Path(tmp.name)
        self.bin = self.dir / "bin"
        self.bin.mkdir()
        (self.bin / "hub_daemon").write_bytes(b"daemon")

    def publish(self):
        with mock.patch.object(publish_ota, "REPO_ROOT", self.dir), \
             mock.patch.object(publish_ota, "MIPS_SEARCH_PATHS", [self.bin]), \
             mock.patch.object(publish_ota, "build_platform", return_value="v4-time64"), \
             contextlib.redirect_stdout(io.StringIO()):
            publish_ota.package_ota(self.dir / "out", "4.2.0")

    def test_the_program_reads_the_installed_path(self):
        header = (REPO_ROOT / "payload/source/ir_tables_mmap.h").read_text()
        self.assertIn(f'IR_TABLES_MMAP_PATH_DEFAULT "/data/harmony/{NAME}"', header)

    def test_online_update(self):
        (self.bin / NAME).write_bytes(b"table")
        self.publish()
        for archive in ("hub_ota.tar.gz", "scripts.tar.gz"):
            with tarfile.open(self.dir / "out" / archive) as tar:
                self.assertEqual(tar.extractfile(f"scripts/{NAME}").read(), b"table", archive)
                # BusyBox tar on the Hub unpacks a folder by name only when it has its own entry
                for folder in ("scripts", "config"):
                    self.assertTrue(tar.getmember(folder).isdir(), f"{archive}: {folder}")

    def test_no_online_update_without_it(self):
        with self.assertRaises(SystemExit) as cm:
            self.publish()
        self.assertIn(NAME, str(cm.exception.code))

    def test_release_bundle(self):
        text = (REPO_ROOT / ".github/workflows/release.yml").read_text()
        self.assertRegex(text, rf"cp -f payload/bin/{re.escape(NAME)} build/output/hub/")
        self.assertRegex(text, rf"cp -f artifacts/hub-binaries/{re.escape(NAME)} staging_hub/scripts/")

    def test_deploy(self):
        self.assertIn(NAME, deploy_hub.REQUIRED_HUB_BINARIES)
        scripts = self.dir / "scripts"
        scripts.mkdir()
        for folder in (self.bin, scripts):   # a release bundle has it in both
            (folder / NAME).write_bytes(b"table")
        d = deploy_hub.HubDeployer(hub_host="hub.invalid", ssh_key="/nonexistent", no_backup=True, dry_run=True)
        d.bin_dir, d.scripts_dir = self.bin, scripts
        with mock.patch.object(d, "platform_file", return_value=self.dir / "none"):
            got = [f for f in d.program_files(None) if NAME in f.dst]
        self.assertEqual([(f.src, f.dst, f.perm) for f in got], [(self.bin / NAME, f"/data/harmony/{NAME}", "644")])


if __name__ == "__main__":
    unittest.main()
