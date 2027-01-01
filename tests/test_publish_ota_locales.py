#!/usr/bin/env python3
"""scripts/publish_ota.py packages on-demand web UI language packs into manifest.json."""
import gzip
import hashlib
import json
import pathlib
import sys
import tempfile
import unittest
from unittest import mock

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "scripts"))

import publish_ota  # noqa: E402


class TestPublishOtaLocales(unittest.TestCase):
    def test_packages_locales_with_keys_hash_and_sha256(self):
        with tempfile.TemporaryDirectory() as tmp:
            t = pathlib.Path(tmp)
            locales_src = t / "locales_src"
            locales_src.mkdir()
            pack_bytes = gzip.compress(
                json.dumps({"code": "zh-Hant", "keysHash": "a1b2c3d4e5f6", "messages": ["hi"]}).encode("utf-8"),
                compresslevel=9,
                mtime=0,
            )
            (locales_src / "zh-Hant.json.gz").write_bytes(pack_bytes)
            (locales_src / "index.json").write_text(
                json.dumps(
                    {
                        "keysHash": "a1b2c3d4e5f6",
                        "locales": {
                            "zh-Hant": {
                                "file": "zh-Hant.json.gz",
                                "size": len(pack_bytes),
                                "sha256": hashlib.sha256(pack_bytes).hexdigest(),
                            }
                        },
                    }
                ),
                encoding="utf-8",
            )
            out = t / "out"
            with mock.patch.object(publish_ota, "LOCALES_SEARCH_PATHS", [locales_src]), \
                 mock.patch.object(publish_ota, "WWW_SEARCH_PATHS", [t / "no_www"]), \
                 mock.patch.object(publish_ota, "MIPS_SEARCH_PATHS", [t / "no_mips"]), \
                 mock.patch.object(publish_ota, "ARM_SEARCH_PATHS", [t / "no_arm"]), \
                 mock.patch.object(publish_ota, "build_platform", return_value="v4"):
                publish_ota.package_ota(out, "4.2.0")

            packaged = out / "locales" / "zh-Hant.json.gz"
            self.assertTrue(packaged.is_file())
            self.assertEqual(packaged.read_bytes(), pack_bytes)
            manifest = json.loads((out / "manifest.json").read_text(encoding="utf-8"))
            entry = manifest["files"]["locales/zh-Hant.json.gz"]
            self.assertEqual(entry["size"], len(pack_bytes))
            self.assertEqual(entry["sha256"], hashlib.sha256(pack_bytes).hexdigest())
            self.assertEqual(entry["keysHash"], "a1b2c3d4e5f6")


if __name__ == "__main__":
    unittest.main()
