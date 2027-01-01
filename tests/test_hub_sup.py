#!/usr/bin/env python3
"""hub_sup (payload/source/hub_sup.c) with stand-ins for the services and scripts, and the loop of
build/kernel6/rc.sh that keeps it running. hub_sup is built with a temporary folder as / and a
round each half second."""
import pathlib
import re
import signal
import subprocess
import tempfile
import time
import unittest

REPO = pathlib.Path(__file__).resolve().parent.parent
SERVICES = ("hub_daemon", "hub_rf", "hub_btstack", "hub_usbwifi")


class SupCase(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = pathlib.Path(tmp.name)
        self.data = self.root / "data/harmony"
        for d in ("tmp", "data/harmony/bin", "data/harmony/config", "sys/class/net/eth1", "sys/bus/spi/devices/spi0.1"):
            (self.root / d).mkdir(parents=True)
        self.sup = self.data / "bin/hub_sup"
        subprocess.run(["gcc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-O1", "-g", f'-DSUP_ROOT="{self.root}"',
                        "-DSUP_TICK=1", "-o", self.sup, REPO / "payload/source/hub_sup.c"], check=True)
        for s in SERVICES:
            self.script(self.data / "bin" / s, f'echo "{s} $$ $*" >> {self.root}/calls\nexec sleep 60')
        # exec would change the command line hub_sup looks for
        for s in SERVICES:
            p = self.data / "bin" / s
            p.write_text(p.read_text().replace("exec sleep 60", "while :; do sleep 0.2; done"))
        self.script(self.data / "bt_pskeys.sh", f'echo pskeys >> {self.root}/calls\nexit $(cat {self.root}/keys_rc)')
        self.script(self.data / "network_manager.sh", f'echo "net $*" >> {self.root}/calls\nexit $(cat {self.root}/net_rc)')
        self.put("keys_rc", "0")
        self.put("net_rc", "0")
        self.put("sys/class/net/eth1/carrier", "1\n")
        self.put("tmp/harmony_sup_go")
        self.addCleanup(self.end)

    def script(self, path, body):
        path.write_text(f"#!/bin/sh\n{body}\n")
        path.chmod(0o755)

    def put(self, name, text=""):
        (self.root / name).write_text(text)

    def start(self):
        self.proc = subprocess.Popen([self.sup])

    def end(self):
        self.put("tmp/harmony_stop")
        if hasattr(self, "proc"):
            self.proc.wait(timeout=10)
        subprocess.run(["pkill", "-9", "-f", f"{self.root}/"])

    def calls(self, start=""):
        f = self.root / "calls"
        return [c for c in (f.read_text().splitlines() if f.exists() else []) if c.startswith(start)]

    def wait(self, what, seconds=12):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if what():
                return
            time.sleep(0.1)
        self.fail(f"not in {seconds} s: calls {self.calls()}, log {self.log()}")

    def pid(self, service):
        return int(self.calls(service)[-1].split()[1])

    def alive(self, pid):
        f = pathlib.Path(f"/proc/{pid}/cmdline")
        return f.exists() and bool(f.read_bytes())

    def log(self):
        f = self.root / "tmp/harmony-init.log"
        return f.read_text() if f.exists() else ""

    def test_start_restart_and_stop(self):
        self.put("tmp/harmony_usb_port_mode", "device\n")
        self.start()
        self.wait(lambda: all(self.calls(s) for s in SERVICES))
        self.assertTrue(self.calls("hub_daemon")[0].endswith(" 8089"))
        self.assertTrue(self.calls("hub_btstack")[0].endswith(" --bcsp /dev/ttyS0 --bcsp-baud 115200"))
        calls = self.calls()
        self.assertLess(calls.index("pskeys"), calls.index(self.calls("hub_btstack")[0]))
        # one that ends: 5 s later again; hub_btstack with its PSKEYs loaded again
        began = time.monotonic()
        for s in ("hub_daemon", "hub_btstack"):
            subprocess.run(["kill", "-9", str(self.pid(s))])
        self.wait(lambda: len(self.calls("hub_daemon")) == 2 and len(self.calls("hub_btstack")) == 2)
        self.assertGreater(time.monotonic() - began, 3.5)
        self.assertEqual(len(self.calls("pskeys")), 2)
        # the stop mark ends hub_sup within a second, not the services; the next one finds them
        pids = [self.pid(s) for s in SERVICES]
        self.put("tmp/harmony_stop")
        self.proc.wait(timeout=2)
        self.assertTrue(all(map(self.alive, pids)))
        (self.root / "tmp/harmony_stop").unlink()
        before = self.calls()
        self.start()
        time.sleep(2)
        self.assertEqual(self.calls(), before)
        # the switches turn a service off while it runs
        self.put("data/harmony/rf_disabled.conf")
        self.put("data/harmony/bt_disabled.conf")
        self.put("data/harmony/ethernet.conf", 'USB_WIFI_SETUP = "0"\n')
        self.wait(lambda: not any(map(self.alive, pids[1:])))
        self.assertTrue(self.alive(pids[0]))

    def test_planned_end(self):
        """hub_btstack that ends with 0 (a bt_page from another address) starts again at once, each time"""
        self.put("more", "...")
        self.script(self.data / "bin/hub_btstack", f"""echo "hub_btstack $$ $*" >> {self.root}/calls
sleep 1.5
m=$(cat {self.root}/more); [ -n "$m" ] && {{ printf %s "${{m#.}}" > {self.root}/more; exit 0; }}
while :; do sleep 0.2; done""")
        self.start()
        self.wait(lambda: len(self.calls("hub_btstack")) == 4)
        self.assertEqual(len(self.calls("pskeys")), 4)
        self.assertNotIn("retry in", self.log())

    def test_nothing_without_go(self):
        (self.root / "tmp/harmony_sup_go").unlink()
        self.start()
        self.assertEqual(self.proc.wait(timeout=3), 0)
        self.assertEqual(self.calls(), [])

    def test_bluetooth_lock_and_silent_chip(self):
        self.put("tmp/hub_btstack.lock")
        self.start()
        self.wait(lambda: self.calls("hub_daemon"))
        time.sleep(1.5)
        self.assertEqual(self.calls("pskeys") + self.calls("hub_btstack"), [])
        self.put("keys_rc", "1")
        (self.root / "tmp/hub_btstack.lock").unlink()
        self.wait(lambda: self.calls("pskeys"))
        time.sleep(1.5)
        self.assertEqual(self.calls("hub_btstack"), [], "started although the chip has no settings")
        self.put("keys_rc", "0")
        self.wait(lambda: self.calls("hub_btstack"))

    def test_hung_script_holds_nothing_back(self):
        self.script(self.data / "network_manager.sh", f"echo net >> {self.root}/calls\nsleep 30")
        self.put("tmp/harmony_net_sup")
        self.start()
        self.wait(lambda: self.calls("net") and self.calls("hub_daemon"))
        subprocess.run(["kill", "-9", str(self.pid("hub_daemon"))])
        self.wait(lambda: len(self.calls("hub_daemon")) == 2)
        self.assertEqual(len(self.calls("net")), 1)

    def test_network_checks(self):
        self.start()
        self.wait(lambda: self.calls("hub_daemon"))
        time.sleep(1)
        self.assertEqual(self.calls("net"), [], "before the network manager handed over")
        self.put("tmp/harmony_net_sup")
        self.wait(lambda: self.calls("net"))
        self.assertEqual(self.calls("net"), ["net check_once 1"])
        time.sleep(5)
        self.assertEqual(len(self.calls("net")), 1, "a healthy network is checked each 30 s")
        # a link that goes: at once, and each 3 s while something is wrong
        self.put("net_rc", "1")
        self.put("sys/class/net/eth1/carrier", "0\n")
        self.wait(lambda: len(self.calls("net")) >= 4, 15)

    def test_stuck_cc2544(self):
        self.start()
        self.wait(lambda: self.calls("hub_rf") and self.calls("hub_btstack"))
        rf, bt = self.pid("hub_rf"), self.pid("hub_btstack")
        reset = self.root / "sys/bus/spi/devices/spi0.1/reset"
        reset.write_text("12\n")
        self.wait(lambda: reset.read_text() == "1\n")
        self.assertFalse(self.alive(rf) or self.alive(bt))
        self.wait(lambda: len(self.calls("hub_rf")) == 2 and len(self.calls("hub_btstack")) == 2)
        self.assertEqual(len(self.calls("pskeys")), 2)

    def test_log_cap(self):
        (self.root / "tmp/harmony-network.log").write_bytes(b"a" * 60000 + b"b" * 10000)
        self.start()
        old = self.root / "tmp/harmony-network.log.1"
        self.wait(old.exists)
        self.assertEqual(old.read_bytes(), b"a" * 6384 + b"b" * 10000)
        self.assertIn("was 70000 bytes", (self.root / "tmp/harmony-network.log").read_text())


class KeeperTest(SupCase):
    """The last loop of rc.sh, its sleeps shortened"""

    def keeper(self):
        text = (REPO / "build/kernel6/rc.sh").read_text()
        text = text[text.rindex("\n_fails=0"):]
        text = re.sub(r"/(data/harmony|tmp)/", lambda m: f"{self.root}/{m.group(1)}/", text)
        text = text.replace("sleep 3600", "sleep 0.2").replace("sleep 3\n", "sleep 0.1\n")
        self.script(self.data / "init.sh", f'echo "init $*" >> {self.root}/calls # harmony_sup_go')
        self.put("tmp/harmony_sup")
        return f'modprobe() {{ echo "modprobe $*" >> {self.root}/calls; }}\n' + text

    def run_keeper(self, text):
        self.proc = subprocess.Popen(["sh", "-c", text])
        self.addCleanup(self.proc.wait)
        self.addCleanup(self.proc.send_signal, signal.SIGKILL)
        self.end = lambda: None

    def test_hub_sup_that_cannot_run(self):
        for body in ("echo sup >> CALLS; exit 1", None):
            with self.subTest(body=body):
                (self.root / "calls").unlink(missing_ok=True)
                text = self.keeper()
                self.put("tmp/harmony_sup_go")
                if body:
                    self.script(self.sup, body.replace("CALLS", f"{self.root}/calls"))
                else:
                    self.sup.write_bytes(b"\x7fELF damaged")
                self.run_keeper(text)
                self.wait(lambda: self.calls("init"))
                time.sleep(0.5)
                self.assertEqual(self.calls(), ["sup"] * (5 if body else 0) + ["modprobe hci_uart", "init start"])
                self.assertIsNone(self.proc.poll(), "PID 1 must not exit")
                self.assertFalse((self.root / "tmp/harmony_sup").exists())
                self.proc.kill()

    def test_waits_for_init_and_stop(self):
        text = self.keeper()
        self.script(self.sup, f"echo sup >> {self.root}/calls; sleep 30")
        (self.root / "tmp/harmony_sup_go").unlink()
        self.run_keeper(text)
        time.sleep(0.6)
        self.assertEqual(self.calls(), [], "an emergency boot starts no service")
        self.put("tmp/harmony_stop")
        self.put("tmp/harmony_sup_go")
        time.sleep(0.6)
        self.assertEqual(self.calls(), [])
        (self.root / "tmp/harmony_stop").unlink()
        self.wait(lambda: self.calls() == ["sup"])
        subprocess.run(["pkill", "-9", "-f", f"{self.sup}"])

    def test_older_init_sh(self):
        text = self.keeper()
        self.script(self.data / "init.sh", f"echo init >> {self.root}/calls")
        (self.root / "tmp/harmony_sup_go").unlink()
        self.run_keeper(text)
        self.wait(lambda: self.calls() == ["modprobe hci_uart"])


# KeeperTest is a SupCase only for its set-up
for _name in [n for n in dir(SupCase) if n.startswith("test_")]:
    setattr(KeeperTest, _name, None)


class NamesTest(unittest.TestCase):
    """What hub_sup runs exists, and every package has it"""

    def test_commands(self):
        text = (REPO / "payload/source/hub_sup.c").read_text()
        self.assertIn('"check_once"', text)
        self.assertIn("\n  check_once)\n", (REPO / "payload/scripts/network_manager.sh").read_text())
        self.assertTrue((REPO / "payload/scripts/bt_pskeys.sh").is_file())
        for arg in ("--bcsp", "--bcsp-baud"):
            self.assertIn(f'"{arg}"', text)
            self.assertIn(f'"{arg}"', (REPO / "payload/source/hub_btstack/bt_main.c").read_text())

    def test_packages(self):
        self.assertRegex((REPO / "scripts/publish_ota.py").read_text(), r'HUB_BINARIES = [^)\]]*"hub_sup"')
        self.assertRegex((REPO / "build/deploy_hub.py").read_text(), r'for b in \("hub_util"[^)]*"hub_sup"')
        update = (REPO / "payload/scripts/update.sh").read_text()
        self.assertRegex(update, r'(?m)^BUNDLE_BINS="[^"]*\bhub_sup\b')
        self.assertRegex(update, r"for b in hub_util [^;]*\bhub_sup\b")


if __name__ == "__main__":
    unittest.main()
