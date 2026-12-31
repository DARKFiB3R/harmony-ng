"""build/kernel6/usb_root.sh: the factory reset of a system on a USB stick (usb_root.sh --reset), on a
folder as on the stick. It empties data/ but for the Bluetooth PSKEY files, which no image has, and
must keep them when it runs again after a power cut at any point."""
import pathlib
import shutil
import subprocess
import tempfile
import unittest

REPO = pathlib.Path(__file__).resolve().parent.parent
SCRIPT = REPO / "build" / "kernel6" / "usb_root.sh"
SH = shutil.which("sh")
PSR = "csr8811-a12.psr"


@unittest.skipUnless(SH, "no sh")
class FactoryReset(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.s = pathlib.Path(self.tmp.name) / "main"
        fw = self.s / "data" / "upper" / "kernel6" / "firmware"
        fw.mkdir(parents=True)
        (fw / PSR).write_bytes(b"pskey")
        (self.s / "data" / "upper" / "etc").mkdir(parents=True)
        (self.s / "data" / "upper" / "etc" / "devices.json").write_text("{}")
        (self.s / "data" / "work").mkdir()
        (self.s / "cache" / "kernel6").mkdir(parents=True)
        self.flag = self.s / "cache" / "kernel6" / "factory-reset"
        self.flag.write_text("")

    def reset(self) -> subprocess.CompletedProcess:
        return subprocess.run([SH, str(SCRIPT), "--reset", str(self.s)], capture_output=True, text=True)

    def psr(self) -> pathlib.Path:
        return self.s / "data" / "upper" / "kernel6" / "firmware" / PSR

    def assert_reset(self) -> None:
        self.assertEqual(self.psr().read_bytes(), b"pskey")
        self.assertFalse((self.s / "data" / "upper" / "etc").exists(), "the settings go")
        self.assertFalse((self.s / "pskeys-keep").exists())
        self.assertFalse(self.flag.exists())

    def test_reset_keeps_the_pskey_files(self):
        out = self.reset()
        self.assertEqual(out.returncode, 0, out.stdout + out.stderr)
        self.assert_reset()
        self.assertTrue((self.s / "cache" / "kernel6").is_dir(), "the cache stays")

    def test_no_flag_no_reset(self):
        self.flag.unlink()
        self.assertEqual(self.reset().returncode, 0)
        self.assertTrue((self.s / "data" / "upper" / "etc" / "devices.json").exists())

    def test_again_after_a_cut_with_the_files_kept_aside(self):
        """cut after the PSKEY files went to pskeys-keep, before data/ went: a second run must not
        delete them (the old block removed pskeys-keep first)"""
        shutil.move(str(self.s / "data" / "upper" / "kernel6" / "firmware"), str(self.s / "pskeys-keep"))
        self.assertEqual(self.reset().returncode, 0)
        self.assert_reset()

    def test_again_after_a_cut_with_data_gone(self):
        shutil.move(str(self.s / "data" / "upper" / "kernel6" / "firmware"), str(self.s / "pskeys-keep"))
        shutil.rmtree(self.s / "data")
        self.assertEqual(self.reset().returncode, 0)
        self.assert_reset()

    def test_again_after_a_cut_with_the_files_back(self):
        """cut after the files were back, before the flag went: the reset runs again, keeping them"""
        self.assertEqual(self.reset().returncode, 0)
        self.flag.write_text("")
        (self.s / "data" / "upper" / "etc").mkdir()
        self.assertEqual(self.reset().returncode, 0)
        self.assert_reset()

    def test_without_pskey_files(self):
        shutil.rmtree(self.s / "data" / "upper" / "kernel6" / "firmware")
        self.assertEqual(self.reset().returncode, 0)
        self.assertFalse((self.s / "data").exists())
        self.assertFalse(self.flag.exists())


@unittest.skipUnless(SH, "no sh")
class NewRoot(unittest.TestCase):
    """usb_root.sh --new: an update's root file system in place at boot, only under the kernel of
    its tag (update.sh kernel6_stick renames the root, then the kernel: a cut between the two leaves
    the old kernel)"""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.s = pathlib.Path(self.tmp.name) / "main"
        self.s.mkdir()
        (self.s / "uImage").write_bytes(b"K" * 24 + bytes.fromhex("12ab007f") + b"K" * 100)
        (self.s / "rootfs.sqfs").write_bytes(b"old")
        (self.s / "rootfs.sqfs.new").write_bytes(b"new")

    def new(self) -> None:
        res = subprocess.run([SH, str(SCRIPT), "--new", str(self.s)], capture_output=True, text=True)
        self.assertEqual(res.returncode, 0, res.stdout + res.stderr)

    def test_the_root_of_this_kernel_goes_in_place(self):
        (self.s / "rootfs.sqfs.new.kernel").write_text("12ab007f\n")
        self.new()
        self.assertEqual((self.s / "rootfs.sqfs").read_bytes(), b"new")
        self.assertEqual(sorted(p.name for p in self.s.iterdir()), ["rootfs.sqfs", "uImage"])

    def test_the_root_of_another_kernel_is_dropped(self):
        (self.s / "rootfs.sqfs.new.kernel").write_text("0badf00d\n")
        self.new()
        self.assertEqual((self.s / "rootfs.sqfs").read_bytes(), b"old")
        self.assertEqual(sorted(p.name for p in self.s.iterdir()), ["rootfs.sqfs", "uImage"])

    def test_a_tag_cut_short_drops_the_root(self):
        """a power cut can leave the tag's file empty or short: it names no kernel"""
        for tag in ("", "\n", "12ab"):
            (self.s / "rootfs.sqfs.new").write_bytes(b"new")
            (self.s / "rootfs.sqfs.new.kernel").write_text(tag)
            self.new()
            self.assertEqual((self.s / "rootfs.sqfs").read_bytes(), b"old", repr(tag))
            self.assertEqual(sorted(p.name for p in self.s.iterdir()), ["rootfs.sqfs", "uImage"])

    def test_a_root_without_a_tag_goes_in_place(self):
        """usb_boot.sh update of an older root file system wrote none"""
        self.new()
        self.assertEqual((self.s / "rootfs.sqfs").read_bytes(), b"new")

    def test_a_tag_without_a_root_goes(self):
        (self.s / "rootfs.sqfs.new").unlink()
        (self.s / "rootfs.sqfs.new.kernel").write_text("12ab007f\n")
        self.new()
        self.assertEqual(sorted(p.name for p in self.s.iterdir()), ["rootfs.sqfs", "uImage"])

@unittest.skipUnless(SH, "no sh")
class Convert(unittest.TestCase):
    """usb_root.sh --convert: the old data-on-stick mode's data/ and cache/ (at the stick's top)
    move into the system usb_boot.sh convert made, with the packages and PSKEY files it left in
    .convert; again after a cut at any point"""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.top = pathlib.Path(self.tmp.name)
        (self.top / "data/upper/etc").mkdir(parents=True)
        (self.top / "data/upper/etc/devices.json").write_text("{}")
        (self.top / "data/upper/usb").mkdir()
        (self.top / "data/work").mkdir()
        (self.top / "cache/kernel6").mkdir(parents=True)
        (self.top / "cache/icons").mkdir()
        self.s = self.top / "harmony/main"
        (self.s / ".convert/firmware").mkdir(parents=True)
        (self.s / ".convert/firmware" / PSR).write_bytes(b"pskey")
        (self.s / ".convert/kernel6/pkg/b/usb-wifi").mkdir(parents=True)

    def convert(self) -> subprocess.CompletedProcess:
        return subprocess.run([SH, str(SCRIPT), "--convert", str(self.s)], capture_output=True, text=True)

    def assert_converted(self) -> None:
        self.assertEqual((self.s / "data/upper/etc/devices.json").read_text(), "{}")
        self.assertEqual((self.s / "data/upper/kernel6/firmware" / PSR).read_bytes(), b"pskey")
        self.assertTrue((self.s / "data/work").is_dir())
        self.assertTrue((self.s / "cache/icons").is_dir())
        self.assertTrue((self.s / "cache/kernel6/pkg/b/usb-wifi").is_dir())
        self.assertFalse((self.s / "data/upper/usb").exists(), "the old mount point goes")
        self.assertFalse((self.s / ".convert").exists())
        self.assertFalse((self.top / "data").exists() or (self.top / "cache").exists())

    def test_convert(self):
        out = self.convert()
        self.assertEqual(out.returncode, 0, out.stdout + out.stderr)
        self.assert_converted()

    def test_again_after_a_cut(self):
        """cut after data/ moved, before cache/ and the packages"""
        shutil.move(str(self.top / "data"), str(self.s / "data"))
        self.assertEqual(self.convert().returncode, 0)
        self.assert_converted()

    def test_packages_put_on_the_system_before_its_first_boot(self):
        """usb_boot.sh packages made cache/ in the system already: the old cache/ is merged into it,
        the new packages stay"""
        (self.top / "cache/plugins").mkdir()
        (self.top / "cache/plugins/p.so").write_text("plugin")
        (self.s / "cache/kernel6/pkg/new/usb-wifi6").mkdir(parents=True)
        out = self.convert()
        self.assertEqual(out.returncode, 0, out.stdout + out.stderr)
        self.assert_converted()
        self.assertEqual((self.s / "cache/plugins/p.so").read_text(), "plugin")
        self.assertTrue((self.s / "cache/kernel6/pkg/new/usb-wifi6").is_dir())

    def test_the_boot_converts_before_anything_else(self):
        """the first boot moves the data (convert) before the new root and the factory reset"""
        text = SCRIPT.read_text()
        main = text[text.index('S=/usb/harmony/$SYS'):]
        self.assertLess(main.index('convert "$S"'), main.index('new_root "$S"'))
        self.assertLess(main.index('new_root "$S"'), main.index('factory_reset "$S"'))

    def test_nothing_to_convert(self):
        shutil.rmtree(self.s / ".convert")
        self.assertEqual(self.convert().returncode, 0)
        self.assertTrue((self.top / "data/upper/etc/devices.json").exists(), "an ordinary system: nothing moves")


@unittest.skipUnless(SH, "no sh")
class Seed(unittest.TestCase):
    """usb_root.sh --seed: unpack a host-prepared stick's .seed/ tarballs, PSKEYs, and kpkgs."""

    def setUp(self):
        import io
        import tarfile

        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.s = pathlib.Path(self.tmp.name) / "main"
        seed = self.s / ".seed"
        (seed / "firmware").mkdir(parents=True)
        (seed / "kpkg").mkdir(parents=True)
        (seed / "firmware" / PSR).write_bytes(b"pskey-seed")

        def write_tar(path: pathlib.Path, files: dict[str, bytes], symlinks: dict[str, str] | None = None) -> None:
            with tarfile.open(path, "w:gz") as tar:
                for name, data in files.items():
                    info = tarfile.TarInfo(name)
                    info.size = len(data)
                    info.mode = 0o644
                    tar.addfile(info, io.BytesIO(data))
                for name, target in (symlinks or {}).items():
                    info = tarfile.TarInfo(name)
                    info.type = tarfile.SYMTYPE
                    info.linkname = target
                    tar.addfile(info)

        write_tar(
            seed / "upper.tar.gz",
            {"harmony/config/devices.json": b'{"ok":true}'},
            {"harmony/icons.tar.gz": "/cache/icons.tar.gz"},
        )
        write_tar(seed / "cache.tar.gz", {"plugins/p.so": b"plugin-bin"})
        write_tar(seed / "kpkg" / "usb-wifi.tar.gz", {"PACKAGE": b"name=usb-wifi\nbuild=abcd1234\n"})

    def seed(self) -> subprocess.CompletedProcess:
        return subprocess.run([SH, str(SCRIPT), "--seed", str(self.s)], capture_output=True, text=True)

    def test_seed_unpacks_data_cache_pskeys_kpkg_and_cleans_up(self):
        res = self.seed()
        self.assertEqual(res.returncode, 0, res.stdout + res.stderr)
        self.assertEqual((self.s / "data/upper/harmony/config/devices.json").read_bytes(), b'{"ok":true}')
        self.assertEqual((self.s / "data/upper/harmony/icons.tar.gz").readlink().as_posix(), "/cache/icons.tar.gz")
        self.assertEqual((self.s / "cache/plugins/p.so").read_bytes(), b"plugin-bin")
        self.assertEqual((self.s / "data/upper/kernel6/firmware" / PSR).read_bytes(), b"pskey-seed")
        self.assertTrue((self.s / "cache/kernel6/pkg/abcd1234/usb-wifi/PACKAGE").is_file())
        self.assertFalse((self.s / ".seed").exists())

    def test_seed_is_idempotent_without_seed_dir(self):
        shutil.rmtree(self.s / ".seed")
        res = self.seed()
        self.assertEqual(res.returncode, 0, res.stdout + res.stderr)


if __name__ == "__main__":
    unittest.main()
