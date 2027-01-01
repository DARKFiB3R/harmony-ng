#!/usr/bin/env python3
"""Ensure the helper binary executed by media_cover.c (hub_cover) is packaged and installed
by every Hub install path: publish_ota.py, deploy_hub.py, and update.sh (bundle + fallback)."""
import ast
import pathlib
import re
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent


def media_cover_helper_name() -> str:
    hdr = (REPO_ROOT / "payload" / "source" / "media_cover.h").read_text()
    m = re.search(r'#define\s+MEDIA_COVER_HELPER_BIN_DEFAULT\s+"(/data/harmony/bin/([^"]+))"', hdr)
    if not m:
        raise AssertionError("MEDIA_COVER_HELPER_BIN_DEFAULT not found in media_cover.h")
    return m.group(2)


class HubCoverPackagingTest(unittest.TestCase):
    def test_helper_in_publish_ota(self):
        helper = media_cover_helper_name()
        tree = ast.parse((REPO_ROOT / "scripts" / "publish_ota.py").read_text())
        hub_bins = None
        for node in tree.body:
            if isinstance(node, ast.Assign) and any(isinstance(t, ast.Name) and t.id == "HUB_BINARIES" for t in node.targets):
                hub_bins = ast.literal_eval(node.value)
                break
        self.assertIsNotNone(hub_bins, "HUB_BINARIES not found in scripts/publish_ota.py")
        self.assertIn(helper, hub_bins,
                      f"{helper} missing from scripts/publish_ota.py HUB_BINARIES")

    def test_helper_in_deploy_hub(self):
        helper = media_cover_helper_name()
        text = (REPO_ROOT / "build" / "deploy_hub.py").read_text()
        m = re.search(r"def program_files\(.*?\n(.*?)(?=\n    def |\Z)", text, re.S)
        self.assertIsNotNone(m, "program_files() not found in build/deploy_hub.py")
        bm = re.search(r"for b in \(([^)]+)\):", m.group(1))
        self.assertIsNotNone(bm, "binary tuple not found in program_files()")
        bins = re.findall(r'"([^"]+)"', bm.group(1))
        self.assertIn(helper, bins,
                      f"{helper} missing from build/deploy_hub.py program_files() ({bins})")

    def test_helper_in_update_sh_bundle_and_fallback(self):
        helper = media_cover_helper_name()
        text = (REPO_ROOT / "payload" / "scripts" / "update.sh").read_text()

        bundle = re.search(r'^BUNDLE_BINS="([^"]+)"', text, re.M)
        self.assertIsNotNone(bundle, "BUNDLE_BINS not found in payload/scripts/update.sh")
        self.assertIn(helper, bundle.group(1).split(),
                      f"{helper} missing from update.sh BUNDLE_BINS ({bundle.group(1)})")

        fallback = re.search(r"for b in (hub_util [^;]+); do", text)
        self.assertIsNotNone(fallback, "fallback binary loop not found in payload/scripts/update.sh")
        self.assertIn(helper, fallback.group(1).split(),
                      f"{helper} missing from update.sh fallback loop ({fallback.group(1)})")


if __name__ == "__main__":
    unittest.main()
