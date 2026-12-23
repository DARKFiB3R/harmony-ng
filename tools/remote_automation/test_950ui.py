import importlib.util
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch


spec = importlib.util.spec_from_file_location("driver_950", Path(__file__).with_name("950ui.py"))
ui = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ui)


class Commands(unittest.TestCase):
    def test_complete_path(self):
        self.assertEqual(ui.sequence("down 120 245; move 120 115 400; sleep 150; up"),
                         ["path 120 245 120 115 400 120 115 150"])
        self.assertEqual(ui.sequence("tap 1 2; left; key activities"),
                         ["tap 1 2 60", "swipe 200 170 40 170 180 0", "key 364 60"])

    def test_reject_bypasses_before_remote_call(self):
        bad = ["tap 0 0; keydown 116", "emit /dev/input/event0 1 116 1", "shot", "kpatch on",
               "peek c01dd9e0 4", "tap 0 0\nEOF\nkey power", "tap 240 0", "tap bad 0",
               "key back", "key 158", "key 999", "key power", "key 116", "down 0 0",
               "down 0 0; key activities; up", "swipe 0 0 200 200 10000 99"]
        with patch.object(ui, "act") as act, patch.object(ui, "run_remote") as transport:
            for phrase in bad:
                with self.subTest(phrase=phrase), self.assertRaises(ValueError):
                    ui.main(["do", phrase])
            act.assert_not_called()
            transport.assert_not_called()

    def test_rf_and_still(self):
        self.assertEqual(ui.canonical(["key", "power"], True), "key 116 60")
        self.assertEqual(ui.canonical(["key", "rockerdown"]), "key 74 60")
        self.assertEqual(ui.canonical(["swipe", "1", "2", "3", "4", "50", "1"]), "swipe 1 2 3 4 50 100")

    def test_named_jumps(self):
        self.assertEqual(ui.sequence("go preferences; go activities; go graphic-themes"),
                         ["go 8", "go 1", "go 15"])
        self.assertEqual(ui.canonical(["go", "device", "1"]), "go 21 1")
        for args in (["go", "factory-reset"], ["go", "device"], ["go", "power", "1"], ["go", "999"]):
            with self.assertRaises(ValueError):
                ui.canonical(args)
        response = b'{"ok":true,"status":"jumped","jump_target":8,"ready":true,"settled":true}\n'
        with patch.object(ui, "helper", return_value=subprocess.CompletedProcess([], 0, response, b"")):
            ui.act(["go 8"])
            with self.assertRaises(ValueError):
                ui.act(["go 9"])

    def test_failure_propagates_and_receipts_required(self):
        verified = (json.dumps({"ok": True, "status": "verified", "view": "settings"}) + "\n").encode()
        with patch.object(ui, "helper", return_value=subprocess.CompletedProcess([], 0, verified, b"")):
            ui.act(["tap 1 2 60"])
            with self.assertRaises(ValueError):
                ui.act(["tap 1 2 60", "tap 3 4 60"])
        with patch.object(ui, "helper", return_value=subprocess.CompletedProcess([], 7, b"", b"failed")):
            with self.assertRaises(SystemExit) as failed:
                ui.act(["tap 1 2 60"])
            self.assertEqual(failed.exception.code, 7)

    def test_reinstall_only_before_input_execution(self):
        missing = subprocess.CompletedProcess([], 125, b"", b"ui_inject missing or outdated\n")
        success = subprocess.CompletedProcess([], 0, b"verified", b"")
        with patch.object(ui, "run_remote", side_effect=[missing, success]) as remote, \
                patch.object(ui, "install") as install:
            self.assertIs(ui.helper(["run"], b"tap 1 2 60\n"), success)
            install.assert_called_once_with(quiet=True)
            self.assertEqual(remote.call_count, 2)
        failed = subprocess.CompletedProcess([], 125, b"partial receipt", b"ui_inject missing or outdated\n")
        with patch.object(ui, "run_remote", return_value=failed) as remote, \
                patch.object(ui, "install") as install:
            self.assertIs(ui.helper(["run"]), failed)
            install.assert_not_called()
            remote.assert_called_once()

    def test_png_geometry(self):
        with tempfile.TemporaryDirectory() as temp:
            target = Path(temp) / "test.png"
            ui.write_png(bytes([0, 248]), target, w=1, h=1)
            self.assertEqual(target.read_bytes()[:8], b"\x89PNG\r\n\x1a\n")
            with self.assertRaises(ValueError):
                ui.write_png(b"\x00", target, w=1, h=1)


if __name__ == "__main__":
    unittest.main()
