#!/usr/bin/env python3
"""payload/scripts/net_disk.sh: the disk on the network (docs/NET_DISK.md), run on a file instead of
/dev/nbd0, with stand-ins for nbd_client, mount and the ext4 tools. The kernel's side needs a Hub."""

from __future__ import annotations

import os
import pathlib
import re
import subprocess
import sys
import tempfile
import unittest

REPO_DIR = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_DIR / "tests"))
from test_update_kernel6 import function_text  # noqa: E402
from hub_harness import HubHarness, build_hub_daemon_test  # noqa: E402

SCRIPT = REPO_DIR / "payload" / "scripts" / "net_disk.sh"
BUILD = "0123456789abcdef"
PORT = 18497
KB = 1024
# what the stand-ins leave behind: connected = $SYS/pid, mounted = a line in $MOUNTS
STUBS = {
    "nbd_client": """case "$1" in
connect) [ -e @/noserver ] && { echo "nbd_client: refused" >&2; exit 1; }
  echo 1 > @/sys/block/nbd0/pid; ln -s "$8" "$7" ;;
disconnect) rm -f @/sys/block/nbd0/pid ;;
esac""",
    "mke2fs": """while [ $# -gt 2 ]; do [ "$1" = -U ] && u=$2; shift; done
printf '\\123\\357' | dd of="$1" bs=1 seek=1080 conv=notrunc 2>/dev/null
for h in $(echo "$u" | tr -d - | sed 's/../& /g'); do printf "\\\\$(printf %03o 0x$h)"; done |
  dd of="$1" bs=1 seek=1128 conv=notrunc 2>/dev/null
echo "$1" > @/formatted""",
    "e2fsck": "exit 0",
    "mount": 'echo "@/dev/nbd0 @/tmp/netdisk.mnt ext4 rw,noatime 0 0" > @/proc/mounts',
    "umount": ": > @/proc/mounts",
    "modprobe": "exit 0",
    "wget": 'echo "$*" >> @/actions',
}


class NetDisk(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = r = pathlib.Path(tmp.name)
        for d in ("data/harmony/bin", "tmp", "dev", "proc", "sys/block/nbd0", "cache/www/assets/themes", "path",
                  f"cache/kernel6/pkg/{BUILD}/nbd/bin", "usr/lib/kernel6", "sys/class/net/ath0"):
            (r / d).mkdir(parents=True)
        (r / "usr/lib/kernel6/kpkg.build").write_text(BUILD + "\n")
        (r / "proc/mounts").write_text("")
        (r / "proc/filesystems").write_text("\text4\n")
        (r / "sys/block/nbd0/size").write_text("4096\n")
        (r / "sys/block/nbd0/ro").write_text("0\n")
        self.disk = r / "dev/nbd0"
        self.disk.write_bytes(bytes(2048 * KB))
        self.unit("unit-one")
        for name, text in STUBS.items():
            where = f"cache/kernel6/pkg/{BUILD}/nbd/bin" if name in ("nbd_client", "mke2fs", "e2fsck") else "path"
            self.tool(r / where / name, text.replace("@", str(r)))
        text = re.sub(r"(?<![\w/.$}-])/(data|tmp|dev|proc|sys|cache|usr/lib)/(?!null)",
                      lambda m: f"{r}{m.group(0)}", SCRIPT.read_text())
        # a file takes no O_DIRECT everywhere; the loop itself is not under test
        text = text.replace(" iflag=direct", "").replace('sh "$0" run <', "true <")
        self.script = r / "net_disk.sh"
        self.script.write_text(text)

    @staticmethod
    def tool(path, text):
        path.write_text("#!/bin/sh\n" + text + "\n")
        path.chmod(0o755)

    def unit(self, name):
        self.tool(self.root / "data/harmony/bin/hub_util", f"echo {name}")

    def run_it(self, *args, rc=0):
        env = {**os.environ, "PATH": f"{self.root / 'path'}:{os.environ['PATH']}"}
        p = subprocess.run(["sh", str(self.script), *args], env=env, capture_output=True, text=True, timeout=30)
        self.assertEqual(p.returncode, rc, p.stdout + p.stderr)
        return p.stdout

    def status(self):
        return dict(ln.split("=", 1) for ln in self.run_it("status").splitlines())

    def flash(self, name, data=b"x" * 3000):
        path = self.root / "cache" / name
        path.write_bytes(data)
        return path

    def test_an_empty_disk_is_formatted_and_takes_the_files(self):
        theme, wasm, icons = (self.flash(n, n.encode() * 50) for n in
                              ("www/assets/themes/dark.tar", "www/assets/remote_render.wasm.gz", "icons.tar.gz"))
        page = self.flash("www/assets/remote_render.js.gz")
        self.run_it("setup", "server", "10809", "disk1")
        st = self.status()
        self.assertEqual((st["state"], st["host"], st["port"], st["export"]), ("up", "server", "10809", "disk1"))
        self.assertEqual((self.root / "formatted").read_text().strip(), str(self.disk))
        link = self.root / "tmp/netdisk"
        for old, new in ((theme, "www/assets/themes/dark.tar"), (wasm, "www/assets/remote_render.wasm.gz"),
                         (icons, "icons.tar.gz")):
            self.assertFalse(old.exists(), old)
            self.assertEqual((link / new).read_bytes()[:12], str(old.relative_to(self.root / "cache")).encode()[:12])
        self.assertTrue(page.exists(), "the web app itself stays on flash")

    def test_off_brings_the_files_back(self):
        theme = self.flash("www/assets/themes/dark.tar")
        self.run_it("setup", "server", "10809", "disk1")
        self.run_it("off")
        self.assertEqual(theme.read_bytes(), b"x" * 3000)
        self.assertEqual(self.status(), {"state": "off", "message": ""})
        self.assertFalse((self.root / "tmp/netdisk").is_symlink())
        self.assertFalse((self.root / "sys/block/nbd0/pid").exists())

    def with_icons_and_a_plugin(self):
        d = self.root / "data/harmony"
        for name in ("custom_icons/custom_cat.png", "stock_icons/tv.png", "plugins/demo/manifest.json",
                     "plugins/demo/demo"):
            (d / name).parent.mkdir(parents=True, exist_ok=True)
            (d / name).write_text(name)
        (d / "stock_icons/names.txt").write_text("tv")
        (d / "plugins/demo/demo").chmod(0o755)
        return d

    def test_icons_and_plugins_leave_links_and_come_back(self):
        d = self.with_icons_and_a_plugin()
        names = ("custom_icons/custom_cat.png", "stock_icons/tv.png", "plugins/demo")
        self.run_it("setup", "server", "10809", "disk1")
        for n in names:
            self.assertEqual(os.readlink(d / n), f"{self.root}/tmp/netdisk/{n}")
        self.assertEqual((d / "plugins/demo/demo").read_text(), "plugins/demo/demo")
        self.assertTrue(os.access(d / "plugins/demo/demo", os.X_OK))
        self.assertFalse((d / "stock_icons/names.txt").is_symlink())
        self.assertEqual([p.name for p in (d / "plugins").iterdir()], ["demo"])
        self.run_it("off")
        for n in names:
            self.assertFalse((d / n).is_symlink(), n)
        self.assertEqual((d / "custom_icons/custom_cat.png").read_text(), "custom_icons/custom_cat.png")
        self.assertEqual((d / "plugins/demo/demo").read_text(), "plugins/demo/demo")
        self.assertFalse((self.root / "tmp/netdisk.mnt/plugins/demo").exists())

    def test_off_without_room_stays_in_use(self):
        d = self.with_icons_and_a_plugin()
        self.run_it("setup", "server", "10809", "disk1")
        self.tool(self.root / "path/df", "echo head; echo 'mtd 10176 9200 976 91% /'")
        self.run_it("off", rc=4)
        self.assertTrue((d / "plugins/demo").is_symlink())
        self.assertTrue((self.root / "data/harmony/net_disk.conf").exists())
        self.assertIn("976 KB are free", self.status()["message"])

    def test_what_is_deleted_on_the_hub_goes_from_the_disk(self):
        d = self.with_icons_and_a_plugin()
        self.run_it("setup", "server", "10809", "disk1")
        (d / "plugins/demo").unlink()
        (d / "stock_icons/tv.png").unlink()
        self.run_it("setup", "server", "10809", "disk1")
        mnt = self.root / "tmp/netdisk.mnt"
        self.assertFalse((mnt / "plugins/demo").exists() or (mnt / "stock_icons/tv.png").exists())
        # a factory reset takes the links: uploaded icons are there again
        (d / "custom_icons/custom_cat.png").unlink()
        self.run_it("setup", "server", "10809", "disk1")
        self.assertEqual((d / "custom_icons/custom_cat.png").read_text(), "custom_icons/custom_cat.png")

    def test_other_data_is_kept_without_erase(self):
        self.disk.write_bytes(b"\x01" + bytes(2048 * KB - 1))
        before = self.disk.read_bytes()
        theme = self.flash("www/assets/themes/dark.tar")
        self.run_it("setup", "server", "10809", "disk1", rc=3)
        self.assertEqual(self.disk.read_bytes(), before)
        self.assertTrue(theme.exists())
        self.assertEqual(self.status()["state"], "not-ours")
        self.assertFalse((self.root / "data/harmony/net_disk.conf").exists())
        self.run_it("setup", "server", "10809", "disk1", "erase")
        self.assertEqual(self.status()["state"], "up")

    def test_the_disk_of_another_hub_is_not_ours(self):
        self.run_it("setup", "server", "10809", "disk1")
        self.run_it("off")
        (self.root / "formatted").unlink()
        self.assertIn("content=ours", self.run_it("probe", "server", "10809", "disk1"))
        self.run_it("setup", "server", "10809", "disk1")
        self.assertFalse((self.root / "formatted").exists(), "its own disk is not formatted again")
        self.run_it("off")
        self.unit("unit-two")
        self.assertIn("content=other", self.run_it("probe", "server", "10809", "disk1"))
        self.run_it("setup", "server", "10809", "disk1", rc=3)

    def test_another_disk_is_refused_while_one_is_in_use(self):
        d = self.with_icons_and_a_plugin()
        self.run_it("setup", "server", "10809", "disk1")
        for other in (("server", "10809", "disk2"), ("server", "10810", "disk1"), ("nas", "10809", "disk1")):
            self.run_it("setup", *other, rc=1)
        st = self.status()
        self.assertEqual((st["state"], st["host"], st["export"]), ("up", "server", "disk1"))
        self.assertEqual((d / "plugins/demo/demo").read_text(), "plugins/demo/demo")

    def test_a_failed_set_up_of_the_disk_in_use_keeps_trying_it(self):
        self.run_it("setup", "server", "10809", "disk1")
        pid, ro = self.root / "tmp/netdisk.pid", self.root / "sys/block/nbd0/ro"
        mount = (self.root / "path/mount").read_text()
        ro.write_text("1\n")
        self.run_it("setup", "server", "10809", "disk1", rc=1)
        self.assertTrue(pid.exists(), "read-only: the loop runs again")
        ro.write_text("0\n")
        self.tool(self.root / "path/mount", "exit 1")
        self.run_it("setup", "server", "10809", "disk1", rc=1)
        self.assertTrue(pid.exists(), "no mount: the loop runs again")
        (self.root / "path/mount").write_text(mount)
        self.disk.write_bytes(b"\x01" + bytes(2048 * KB - 1))
        self.run_it("setup", "server", "10809", "disk1", rc=3)
        self.assertTrue(pid.exists(), "other data: the loop runs again")

    def test_nothing_changes_during_an_update(self):
        d = self.with_icons_and_a_plugin()
        self.run_it("setup", "server", "10809", "disk1")
        lock = self.root / "tmp/ota_update.lock"
        lock.mkdir()
        (lock / "pid").write_text(f"{os.getpid()}\n")
        self.run_it("off", rc=1)
        self.run_it("setup", "server", "10809", "disk1", rc=1)
        self.assertTrue((d / "plugins/demo").is_symlink())
        self.assertEqual(self.status()["state"], "up")

    def test_no_server(self):
        (self.root / "noserver").write_text("")
        self.run_it("setup", "server", "10809", "disk1", rc=1)
        st = self.status()
        self.assertEqual(st["state"], "connecting")
        self.assertIn("refused", st["message"])

    def test_the_link_gone_is_connecting(self):
        """nbd_client takes the link away when the server is lost: status must not touch the mount"""
        self.run_it("setup", "server", "10809", "disk1")
        (self.root / "tmp/netdisk").unlink()
        st = self.status()
        self.assertEqual(st["state"], "connecting")
        self.assertNotIn("free_kb", st)

    def test_bad_addresses(self):
        for a in (("-x", "1", "d"), ("a;b", "1", "d"), ("h", "0", "d"), ("h", "65536", "d"), ("h", "1", "d/e"),
                  ("h", "1", "")):
            self.run_it("setup", *a, rc=2)


class Update(unittest.TestCase):
    """update.sh with the disk: the large downloads of a 32 MB Hub, and the themes"""

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = r = pathlib.Path(tmp.name)
        for d in ("tmp/netdisk/ota", "tmp/netdisk/www", "tmp/ota_update", "data/harmony/bin", "cache"):
            (r / d).mkdir(parents=True)

    def sh(self, text, low=True):
        r = self.root
        funcs = "".join(function_text(n) for n in ("net_dl_drop", "download_big", "store_root", "stored_ok", "net_www", "unpack_scripts"))
        head = f"""NET_DL=/tmp/netdisk/ota TMPDIR=/tmp/ota_update K6_ROOT_NEW=/cache/rootfs.sqfs.new
low_ram() {{ {"true" if low else "false"}; }}
download_retry() {{ [ ! -e /tmp/full ] || case "$2" in */netdisk/*) return 1 ;; esac; echo "$1" > "$2"; }}
kernel6_root_name() {{ echo harmony-hub-rootfs.sqfs; }}
# the manifest: every file holds "good"
verify_files() {{ for _v in "$@"; do [ "$(cat "${{_v#*=}}")" = good ] || return 1; done; }}
"""
        text = re.sub(r"(?<![\w/.$}-])/(data|tmp|cache)/", lambda m: f"{r}{m.group(0)}", head + funcs + text)
        return subprocess.run(["sh", "-c", text], capture_output=True, text=True, timeout=20).stdout.strip()

    def test_downloads_go_to_the_disk_on_a_32_mb_hub(self):
        disk, ram = self.root / "tmp/netdisk/ota/hub_rf", self.root / "tmp/ota_update/hub_rf"
        self.sh("download_big good hub_rf 1 1")
        self.assertTrue(ram.is_symlink() and disk.exists())
        self.sh("net_dl_drop")
        self.assertFalse(disk.exists())
        ram.unlink()
        self.sh("download_big good hub_rf 1 1", low=False)
        self.assertTrue(ram.is_file() and not ram.is_symlink() and not disk.exists())
        ram.unlink()
        (self.root / "tmp/full").write_text("")
        self.sh("download_big good hub_rf 1 1")
        self.assertTrue(ram.is_file() and not ram.is_symlink(), "the disk fails: RAM")

    def test_what_is_read_back_from_the_disk_is_checked(self):
        """a file that changed after its check never becomes a program or the root file system"""
        self.assertEqual(self.sh("download_big good r 1 1; store_root /tmp/ota_update/r && echo stored"), "stored")
        self.assertEqual(self.sh("echo bad > /tmp/netdisk/ota/r; store_root /tmp/ota_update/r && echo stored"), "")
        bins = self.root / "data/harmony/bin"
        (bins / "hub_rf").write_text("good\n")
        (bins / "hub_daemon.new").write_text("good\n")
        self.assertEqual(self.sh("stored_ok hub_rf hub_daemon && echo ok"), "ok")
        (bins / "hub_daemon.new").write_text("bad\n")
        self.assertEqual(self.sh("stored_ok hub_rf hub_daemon && echo ok"), "")

    def test_scripts_of_an_archive_without_folder_entries(self):
        """BusyBox tar ends with an error for a name that no entry of the archive has"""
        src = self.root / "src"
        for f in ("scripts/a.sh", "config/ca", "bin/hub_rf"):
            (src / f).parent.mkdir(parents=True, exist_ok=True)
            (src / f).write_text(f)
        subprocess.run(["tar", "-czf", self.root / "tmp/a.tgz", "-C", src, "scripts/a.sh", "config/ca", "bin/hub_rf"],
                       check=True)
        (self.root / "tmp/out").mkdir()
        tar = """TAR=bb_tar
bb_tar() {
  command tar "$@" || return 1
  [ "$1" = -xzf ] || return 0
  _a=$2; shift 4
  for _n in "$@"; do command tar -tzf "$_a" | grep -qx "$_n/*" || return 1; done
}
"""
        self.assertEqual(self.sh(tar + "unpack_scripts /tmp/a.tgz /tmp/out && echo ok"), "ok")
        self.assertEqual(sorted(p.name for p in (self.root / "tmp/out").rglob("*") if p.is_file()), ["a.sh", "ca"])
        self.assertEqual(self.sh(tar + "bb_tar -xzf /tmp/a.tgz -C /tmp/out scripts || echo error"), "error")

    def test_themes_of_an_update_go_to_the_disk(self):
        pkg = self.root / "tmp/ota_update/www"
        (pkg / "assets/themes").mkdir(parents=True)
        for n in ("assets/themes/dark.tar", "assets/themes/index.json.gz", "assets/remote_render.wasm.gz", "app.js"):
            (pkg / n).write_text(n)
        self.sh("net_www /tmp/ota_update/www")
        self.assertEqual([str(p.relative_to(pkg)) for p in pkg.rglob("*") if p.is_file()], ["app.js"])
        self.assertEqual((self.root / "tmp/netdisk/www/assets/themes/dark.tar").read_text(), "assets/themes/dark.tar")
        self.assertEqual((self.root / "tmp/netdisk/www/assets/remote_render.wasm.gz").read_text(),
                         "assets/remote_render.wasm.gz")


class Api(unittest.TestCase):
    def test_api(self):
        build_hub_daemon_test()
        with tempfile.TemporaryDirectory() as tmp:
            sh = pathlib.Path(tmp) / "net_disk.sh"
            sh.write_text("printf 'host=nas\\nport=10809\\nexport=disk1\\nstate=up\\nmessage=\\n"
                          "total_kb=2000\\nfree_kb=1500\\n'\n")
            state, flag = pathlib.Path(tmp) / "update_state", pathlib.Path(tmp) / "updating"
            with HubHarness(port=PORT, env={"HARMONY_TEST_TMP_DIR": tmp, "HARMONY_NET_DISK_SH": str(sh),
                                            "HARMONY_TEST_UPDATE_STATE": str(state),
                                            "HARMONY_TEST_UPDATING_FLAG": str(flag)}) as hub:
                want = {"ok": True, "busy": False, "state": "up", "host": "nas", "port": 10809, "export": "disk1",
                        "total_kb": 2000, "free_kb": 1500}
                self.assertEqual(hub.http_get("/api/net-disk"), (200, want))
                for body in ({"action": "setup"}, {"action": "setup", "host": "a;reboot", "export": "d"},
                             {"action": "setup", "host": "a", "export": "$(x)"}, {"action": "x"},
                             {"action": "setup", "host": "a", "export": "d", "port": 0}):
                    self.assertEqual(hub.http_post("/api/net-disk", body)[0], 400, body)
                st, r = hub.http_post("/api/net-disk", {"action": "setup", "host": "nas", "export": "disk2"})
                self.assertEqual(st, 409, "another disk is in use")
                self.assertIn("turn it off first", r["error"])
                flag.touch()
                with open("/proc/uptime") as f:
                    state.write_text(f"state=running\nrun=1\nsince={int(float(f.read().split()[0]))}\n")
                for body in ({"action": "off"}, {"action": "setup", "host": "nas", "export": "disk1"}):
                    st, r = hub.http_post("/api/net-disk", body)
                    self.assertEqual(st, 409, body)
                    self.assertIn("update", r["error"])
                state.unlink()
                flag.unlink()
                st, r = hub.http_post("/api/net-disk", {"action": "setup", "host": "nas", "export": "disk1"})
                self.assertEqual((st, r["busy"]), (202, True))
                self.assertEqual(hub.http_post("/api/net-disk", {"action": "off"})[0], 409)


if __name__ == "__main__":
    unittest.main()
