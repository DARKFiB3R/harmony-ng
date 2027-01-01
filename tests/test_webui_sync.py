#!/usr/bin/env python3
"""build/build_webui.py and deploy_hub.py share one web UI packaging step.

- payload/www/app is replaced as a whole: old hashed bundles and removed files do not stay next to
  the new build;
- a failed gzip, WebAssembly or theme step is a failure, not "built successfully";
- legacy root files (index.html*, favicon.png*, assets/index-*) are cleaned by clean_legacy_www();
- the web app (app/ui) is built into payload/www/app by build_webui.py and, with the same command,
  by the release and development builds; a failed app build leaves no payload/www/app.
No npm, no emcc: the tools' subprocess calls are replaced where needed.
"""

from __future__ import annotations

import contextlib
import io
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

REPO_DIR = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_DIR / "build"))

import build_webui  # noqa: E402


class WebuiSync(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = pathlib.Path(self.tmp.name)
        (self.root / "build").mkdir()
        shutil.copy(REPO_DIR / "build" / "gzip_assets.py", self.root / "build")
        self.dist = self.root / "app" / "ui" / "dist"
        (self.dist / "assets").mkdir(parents=True)
        (self.dist / "index.html").write_text("<html>new</html>")
        (self.dist / "assets" / "index-new.js").write_text("console.log('new')")
        self.www = self.root / "payload" / "www"
        (self.www / "assets" / "themes").mkdir(parents=True)
        (self.www / "assets" / "index-old.js.gz").write_bytes(b"old")
        (self.www / "assets" / "themes" / "removed.tar").write_bytes(b"old theme")
        (self.www / "index.html.gz").write_bytes(b"legacy")

    def tearDown(self):
        self.tmp.cleanup()

    def files(self) -> list[str]:
        return sorted(str(p.relative_to(self.www)) for p in self.www.rglob("*") if p.is_file())

    def test_www_replaced_as_a_whole(self):
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertTrue(build_webui.sync_dist_to_www(self.dist, self.www / "app", self.root))
        self.assertIn("app/assets/index-new.js.gz", self.files())
        self.assertIn("app/index.html.gz", self.files())

    def test_clean_legacy_www_keeps_renderer_and_app(self):
        (self.www / "assets" / "remote_render.wasm").write_bytes(b"wasm")
        (self.www / "app").mkdir(parents=True)
        (self.www / "app" / "index.html.gz").write_bytes(b"app")
        build_webui.clean_legacy_www(self.www)
        self.assertEqual(self.files(), ["app/index.html.gz", "assets/remote_render.wasm", "assets/themes/removed.tar"])

    def test_gzip_failure_is_a_failure(self):
        (self.root / "build" / "gzip_assets.py").write_text("import sys\nsys.exit(3)\n")
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            self.assertFalse(build_webui.sync_dist_to_www(self.dist, self.www, self.root))

    def test_theme_failure_is_a_failure(self):
        (self.root / "tools" / "remote_render").mkdir(parents=True)
        for f in ("build.sh", "build_theme.py"):
            (self.root / "tools" / "remote_render" / f).write_text("")

        def fake_run(cmd, *a, **k):
            rc = 1 if "build_theme.py" in " ".join(map(str, cmd)) else 0
            return subprocess.CompletedProcess(cmd, rc, "", "theme download failed")

        with mock.patch.object(build_webui.shutil, "which", return_value="/usr/bin/emcc"), \
             mock.patch.object(build_webui.subprocess, "run", side_effect=fake_run), \
             contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            self.assertFalse(build_webui.build_remote_render_assets(self.www, self.root))

    def test_build_webui_builds_renderer_and_app(self):
        (self.www / "app" / "assets").mkdir(parents=True)
        (self.www / "app" / "assets" / "index-old-app.js.gz").write_bytes(b"old app")
        with mock.patch.object(build_webui, "build_remote_render_assets", return_value=True) as ren, \
             mock.patch.object(build_webui, "ensure_node_modules", return_value=True), \
             mock.patch.object(build_webui, "run_vite_build", return_value=True) as vite, \
             contextlib.redirect_stdout(io.StringIO()):
            self.assertTrue(build_webui.build_webui(repo_root=self.root))
        ren.assert_called_once_with(self.www, self.root)
        vite.assert_called_once_with(self.root / "app" / "ui", {"HARMONY_ON_DEMAND_LOCALES": "1"})
        self.assertEqual(self.files(), ["app/assets/index-new.js.gz", "app/index.html.gz",
                                        "assets/themes/removed.tar"])

    def test_new_app_failure_is_a_failure(self):
        with mock.patch.object(build_webui, "build_remote_render_assets", return_value=True), \
             mock.patch.object(build_webui, "ensure_node_modules", return_value=True), \
             mock.patch.object(build_webui, "run_vite_build", return_value=False), \
             contextlib.redirect_stdout(io.StringIO()):
            self.assertFalse(build_webui.build_webui(repo_root=self.root))

    def test_failed_new_app_build_leaves_no_app(self):
        """A failed gzip leaves the app's raw files: a deploy would upload them"""
        (self.root / "build" / "gzip_assets.py").write_text("import sys\nsys.exit(3)\n")
        with mock.patch.object(build_webui, "ensure_node_modules", return_value=True), \
             mock.patch.object(build_webui, "run_vite_build", return_value=True), \
             contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            self.assertFalse(build_webui.build_app(self.www, self.root))
        self.assertFalse((self.www / "app").exists())
        self.assertIn("index.html.gz", self.files())

    def test_app_only_builds_just_the_app_into_payload_www(self):
        with mock.patch.object(sys, "argv", ["build_webui.py", "--app-only"]), \
             mock.patch.object(build_webui, "build_app", return_value=True) as app, \
             mock.patch.object(build_webui, "build_webui") as full, \
             self.assertRaises(SystemExit) as end:
            build_webui.main()
        self.assertEqual(end.exception.code, 0)
        app.assert_called_once_with(REPO_DIR / "payload" / "www", REPO_DIR)
        full.assert_not_called()

    def test_release_and_development_builds_build_the_new_app(self):
        # ci_build_all.sh builds every nightly, pull request and branch build: a package
        # without www/app would leave a Hub without /app/, or with an older one
        for script in (".github/workflows/release.yml", "build/ci_build_all.sh"):
            with self.subTest(script=script):
                text = (REPO_DIR / script).read_text(encoding="utf-8")
                gz = text.index("build/gzip_assets.py payload/www\n")
                self.assertGreater(text.find("build/build_webui.py --app-only\n"), gz)


if __name__ == "__main__":
    unittest.main(verbosity=2)
