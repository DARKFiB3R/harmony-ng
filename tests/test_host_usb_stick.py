#!/usr/bin/env python3
"""Tests for tools/host_usb_stick.py (allow-list USB guards, staging, and re-verification)."""

from __future__ import annotations

import json
import pathlib
import sys
import tempfile
import unittest
from unittest import mock

REPO = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))

import host_usb_stick as hus  # noqa: E402


class HostUsbStickTests(unittest.TestCase):
    def test_linux_lsblk_strict_allowlist(self):
        raw = json.dumps({
            "blockdevices": [
                # Internal NVMe root disk: REJECT
                {
                    "name": "nvme0n1", "type": "disk", "tran": "nvme", "rm": False, "hotplug": False,
                    "size": 512 * 1024**3, "model": "WD Black", "ro": False,
                    "children": [{"mountpoints": ["/"]}, {"mountpoints": ["/boot/efi"]}],
                },
                # Internal SATA disk: REJECT
                {
                    "name": "sda", "type": "disk", "tran": "sata", "rm": False, "hotplug": False,
                    "size": 1000 * 1024**3, "model": "Barracuda", "ro": False,
                    "children": [{"mountpoints": ["/home"]}],
                },
                # USB disk hosting /boot: REJECT
                {
                    "name": "sdb", "type": "disk", "tran": "usb", "rm": True, "hotplug": True,
                    "size": 16 * 1024**3, "model": "BadBoot", "ro": False,
                    "children": [{"mountpoints": ["/boot"]}],
                },
                # Read-only USB stick: REJECT
                {
                    "name": "sdc", "type": "disk", "tran": "usb", "rm": True, "hotplug": True,
                    "size": 16 * 1024**3, "model": "Locked", "ro": True,
                },
                # Tiny USB gadget/card: REJECT
                {
                    "name": "sdd", "type": "disk", "tran": "usb", "rm": True, "hotplug": True,
                    "size": 64 * 1024**2, "model": "Tiny", "ro": False,
                },
                # Real removable USB stick: ALLOW
                {
                    "name": "sde", "type": "disk", "tran": "usb", "rm": True, "hotplug": True,
                    "size": 32 * 1024**3, "model": "Ultra Fit", "vendor": "SanDisk", "serial": "ABC123",
                    "ro": False, "children": [{"label": "HARMONYNG", "mountpoints": ["/media/user/HARMONYNG"]}],
                },
            ]
        })
        sticks = hus.parse_linux_lsblk(raw)
        self.assertEqual([s.id for s in sticks], ["/dev/sde"])
        self.assertEqual(sticks[0].vendor, "SanDisk")
        self.assertEqual(sticks[0].serial, "ABC123")
        self.assertEqual(sticks[0].labels, ("HARMONYNG",))

    def test_macos_disk_infos_strict_allowlist(self):
        infos = [
            # disk0 internal: REJECT
            {
                "DeviceIdentifier": "disk0", "Whole": True, "Internal": True, "BusProtocol": "Apple Fabric",
                "VirtualOrPhysical": "Physical", "Writable": True, "TotalSize": 500 * 1024**3,
            },
            # Thunderbolt/external non-USB: REJECT
            {
                "DeviceIdentifier": "disk2", "Whole": True, "Internal": False, "BusProtocol": "Thunderbolt",
                "VirtualOrPhysical": "Physical", "Writable": True, "TotalSize": 100 * 1024**3,
            },
            # USB virtual disk image: REJECT
            {
                "DeviceIdentifier": "disk3", "Whole": True, "Internal": False, "BusProtocol": "USB",
                "VirtualOrPhysical": "Virtual", "Writable": True, "TotalSize": 16 * 1024**3,
            },
            # Real USB stick: ALLOW
            {
                "DeviceIdentifier": "disk4", "Whole": True, "Internal": False, "BusProtocol": "USB",
                "VirtualOrPhysical": "Physical", "Writable": True, "TotalSize": 16 * 1024**3,
                "MediaName": "Extreme", "DiskUUID": "UUID-4", "ChildLabels": ["USB"],
            },
        ]
        sticks = hus.parse_macos_disk_infos(infos)
        self.assertEqual([s.id for s in sticks], ["/dev/disk4"])

    def test_windows_disks_strict_allowlist(self):
        raw = json.dumps([
            {"Number": 0, "BusType": "NVMe", "IsBoot": True, "IsSystem": True, "IsOffline": False, "IsReadOnly": False,
             "Size": 512 * 1024**3, "DriveLetters": ["C"]},
            {"Number": 1, "BusType": "SATA", "IsBoot": False, "IsSystem": False, "IsOffline": False, "IsReadOnly": False,
             "Size": 1000 * 1024**3, "DriveLetters": ["D"]},
            {"Number": 2, "BusType": "USB", "IsBoot": False, "IsSystem": False, "IsOffline": False, "IsReadOnly": False,
             "Size": 16 * 1024**3, "Model": "DataTraveler", "SerialNumber": "WIN-99", "DriveLetters": ["E"],
             "Labels": ["STICK"]},
            {"Number": 3, "BusType": "USB", "IsBoot": True, "IsSystem": False, "IsOffline": False, "IsReadOnly": False,
             "Size": 32 * 1024**3, "DriveLetters": ["F"]},
        ])
        sticks = hus.parse_windows_disks_json(raw)
        self.assertEqual([s.id for s in sticks], [r"\\.\PhysicalDrive2"])
        self.assertEqual(sticks[0].serial, "WIN-99")

    def test_verify_stick_unchanged_rejects_serial_or_size_change(self):
        orig = hus.UsbStick("/dev/sde", "Ultra", "SanDisk", "SER1", 16 * 1024**3, is_usb=True, is_removable=True)
        swapped = hus.UsbStick("/dev/sde", "Ultra", "SanDisk", "SER2", 16 * 1024**3, is_usb=True, is_removable=True)
        resized = hus.UsbStick("/dev/sde", "Ultra", "SanDisk", "SER1", 32 * 1024**3, is_usb=True, is_removable=True)
        self.assertEqual(hus.verify_stick_unchanged(orig, current=[orig]), orig)
        with self.assertRaises(RuntimeError):
            hus.verify_stick_unchanged(orig, current=[swapped])
        with self.assertRaises(RuntimeError):
            hus.verify_stick_unchanged(orig, current=[resized])
        with self.assertRaises(RuntimeError):
            hus.verify_stick_unchanged(orig, current=[])

    def test_stage_usb_boot_tree_layout(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            src = root / "src"
            src.mkdir()
            kernel = src / "harmony-hub-usb.uImage"
            rootfs = src / "harmony-hub-rootfs.sqfs"
            kpkg = src / "usb-wifi.tar.gz"
            upper = src / "upper.tar.gz"
            cache = src / "cache.tar.gz"
            psr = src / "csr8811-a12.psr"
            for f in (kernel, rootfs, kpkg, upper, cache, psr):
                f.write_bytes(f.name.encode())

            staging = root / "stage"
            hus.stage_usb_boot_tree(
                staging, system="main", kernel=kernel, rootfs=rootfs,
                kpkgs=[kpkg], upper_tar=upper, cache_tar=cache, pskeys=[psr],
            )
            self.assertEqual((staging / "harmony/boot.env").read_text(), "hng_system=main\n")
            self.assertEqual((staging / "harmony/main/uImage").read_bytes(), b"harmony-hub-usb.uImage")
            self.assertEqual((staging / "harmony/main/rootfs.sqfs").read_bytes(), b"harmony-hub-rootfs.sqfs")
            self.assertTrue((staging / "harmony/main/data/upper").is_dir())
            self.assertTrue((staging / "harmony/main/data/work").is_dir())
            self.assertTrue((staging / "harmony/main/cache/kernel6").is_dir())
            self.assertTrue((staging / "harmony/main/.seed/upper.tar.gz").is_file())
            self.assertTrue((staging / "harmony/main/.seed/cache.tar.gz").is_file())
            self.assertTrue((staging / "harmony/main/.seed/firmware/csr8811-a12.psr").is_file())
            self.assertTrue((staging / "harmony/main/.seed/kpkg/usb-wifi.tar.gz").is_file())

    def test_mke2fs_command_respects_bundled_config(self):
        with tempfile.TemporaryDirectory() as td:
            d = pathlib.Path(td)
            mk = d / "mke2fs"
            mk.write_bytes(b"bin")
            cmd_sys = hus.mke2fs_command(mk, d, "/dev/sde")
            self.assertIn("^metadata_csum_seed", cmd_sys)
            self.assertIsNone(hus.mke2fs_config(mk))
            conf = d / "mke2fs.conf"
            conf.write_text("[defaults]\n")
            cmd_bundled = hus.mke2fs_command(mk, d, "/dev/sde")
            self.assertNotIn("^metadata_csum_seed", cmd_bundled)
            self.assertEqual(hus.mke2fs_config(mk), conf)

    def test_windows_write_script_uses_createfile_and_raw_guard(self):
        script = hus._windows_write_script()
        self.assertIn("CreateFileW", script)
        self.assertNotIn("[System.IO.File]::Open(", script)
        self.assertIn("PartitionStyle -ne 'RAW'", script)
        # Raw handle must be opened/probed before Clear-Disk runs
        self.assertLess(script.index("[RawDisk]::OpenWrite"), script.index("Clear-Disk"))
        self.assertEqual(hus._ps_quote(r"C:\Users\Jan O'Neil\img.ext4"), r"'C:\Users\Jan O''Neil\img.ext4'")

    def test_windows_elevated_arguments_use_double_quotes(self):
        """-File takes single quotes literally; the outer command holds the arguments as one PowerShell string"""
        for serial in ("SER 42", ""):
            with self.subTest(serial=serial), tempfile.TemporaryDirectory(prefix="Jan O'Neil ") as td:
                staging = pathlib.Path(td) / "stage"
                staging.mkdir()
                stick = hus.UsbStick(id=r"\\.\PhysicalDrive3", model="Ultra", vendor="SanDisk", serial=serial,
                                     size_bytes=16 * 1024**3, is_usb=True, is_removable=True)
                with mock.patch.object(hus.subprocess, "run", return_value=mock.Mock(returncode=0)) as run:
                    hus._run_windows_format(stick, staging, pathlib.Path("mke2fs.exe"))
                outer = run.call_args.args[0][-1]
                args = outer.split("-ArgumentList '", 1)[1].rsplit("'; exit", 1)[0].replace("''", "'")
                self.assertIn(f'-File "{pathlib.Path(td) / "write-usb-stick.ps1"}" ', args)
                self.assertIn(f'-ImagePath "{pathlib.Path(td) / "harmony-usb.ext4"}" ', args)
                self.assertIn(r"-DevicePath \\.\PhysicalDrive3 ", args)
                self.assertEqual('-ExpectedSerial "SER 42"' in args, bool(serial))
                self.assertEqual("-ExpectedSerial" in args, bool(serial))


if __name__ == "__main__":
    unittest.main()
