#!/usr/bin/env python3
"""Host-side discovery, strict safety guards, staging, and ext4 formatting for Harmony USB sticks.

Lets install_hub.py prepare a bootable Linux 6.18 Hub USB stick directly on the user's computer
during the same install run. Linux overlayfs/POSIX/symlink/whiteout state from the Hub is stored as
regular tarballs under /harmony/<system>/.seed/ and unpacked on the Hub's first USB boot by
build/kernel6/usb_root.sh, so staging works losslessly on Linux, macOS, and Windows.

Every destructive operation uses strict allow-list guards: a disk must be on the USB bus, removable
(non-internal), writable, at least 256 MiB, and never host boot/system/OS/swap mounts. The same
guards are re-verified both before elevation and immediately before formatting.
"""

from __future__ import annotations

import dataclasses
import json
import os
import pathlib
import plistlib
import re
import shlex
import shutil
import subprocess
import sys

MIN_STICK_BYTES = 256 * 1024 * 1024
SYSTEM_NAME_RE = re.compile(r"^[A-Za-z0-9_-][A-Za-z0-9._-]{0,31}$")
LINUX_DEV_RE = re.compile(r"^/dev/sd[a-z]+$")
MACOS_DEV_RE = re.compile(r"^/dev/disk[1-9][0-9]*$")
WINDOWS_DEV_RE = re.compile(r"^\\\\\.\\PhysicalDrive[1-9][0-9]*$")

_LINUX_FORBIDDEN_MOUNTS = frozenset({
    "/", "/boot", "/boot/efi", "/efi", "/home", "/usr", "/var", "/etc", "/opt", "/snap", "/nix", "[SWAP]",
})
_MACOS_FORBIDDEN_MOUNTS = frozenset({"/", "/System", "/Users", "/Library", "/Applications"})

_HERE = pathlib.Path(__file__).resolve().parent
_REPO = _HERE.parent


@dataclasses.dataclass(frozen=True)
class UsbStick:
    """A host-attached USB stick that passed every safety guard."""
    id: str
    model: str
    vendor: str
    serial: str
    size_bytes: int
    labels: tuple[str, ...] = ()
    mountpoints: tuple[str, ...] = ()
    is_usb: bool = False
    is_removable: bool = False
    is_system_or_boot: bool = False
    read_only: bool = False

    def size_label(self) -> str:
        gb = self.size_bytes / (1024 ** 3)
        return f"{gb:.1f} GB" if gb >= 1.0 else f"{self.size_bytes // (1024 ** 2)} MB"

    def display_label(self) -> str:
        parts = [p for p in (self.vendor.strip(), self.model.strip()) if p]
        name = " ".join(parts) or "USB flash drive"
        extra = f", labels: {', '.join(self.labels)}" if self.labels else ""
        return f"{name} ({self.size_label()}, {self.id}{extra})"


def valid_system_name(name: str) -> bool:
    return bool(SYSTEM_NAME_RE.fullmatch(name))


def _is_forbidden_linux_mount(mount: str) -> bool:
    if not mount:
        return False
    m = mount.rstrip("/") or "/"
    if m in _LINUX_FORBIDDEN_MOUNTS:
        return True
    return m.startswith("/boot/") or m.startswith("/snap/")


def _collect_lsblk_tree(node: dict) -> tuple[list[str], list[str]]:
    mounts: list[str] = []
    labels: list[str] = []
    for mp in node.get("mountpoints") or ():
        if mp:
            mounts.append(str(mp))
    if node.get("mountpoint"):
        mounts.append(str(node["mountpoint"]))
    if node.get("label"):
        labels.append(str(node["label"]))
    for child in node.get("children") or ():
        if isinstance(child, dict):
            cm, cl = _collect_lsblk_tree(child)
            mounts.extend(cm)
            labels.extend(cl)
    return mounts, labels


def _truthy(val: object) -> bool:
    if isinstance(val, bool):
        return val
    if isinstance(val, (int, float)):
        return val != 0
    if isinstance(val, str):
        return val.strip().lower() in ("1", "true", "yes")
    return False


def parse_linux_lsblk(raw: str) -> list[UsbStick]:
    """Parse `lsblk -J -b` output and return ONLY safe removable USB disks."""
    try:
        data = json.loads(raw)
    except ValueError:
        return []
    devices = data.get("blockdevices") or []
    sticks: list[UsbStick] = []
    for dev in devices:
        if not isinstance(dev, dict):
            continue
        if str(dev.get("type") or "").lower() != "disk":
            continue
        name = str(dev.get("name") or "")
        dev_path = name if name.startswith("/dev/") else f"/dev/{name}"
        if not LINUX_DEV_RE.fullmatch(dev_path):
            continue
        tran = str(dev.get("tran") or "").lower()
        is_usb = tran == "usb"
        is_rm = _truthy(dev.get("rm")) or (_truthy(dev.get("hotplug")) and is_usb)
        read_only = _truthy(dev.get("ro"))
        size = int(dev.get("size") or 0)
        mounts, labels = _collect_lsblk_tree(dev)
        is_system = any(_is_forbidden_linux_mount(m) for m in mounts)
        if not (is_usb and is_rm and not read_only and not is_system and size >= MIN_STICK_BYTES):
            continue
        sticks.append(UsbStick(
            id=dev_path,
            model=str(dev.get("model") or "").strip(),
            vendor=str(dev.get("vendor") or "").strip(),
            serial=str(dev.get("serial") or "").strip(),
            size_bytes=size,
            labels=tuple(dict.fromkeys(labels)),
            mountpoints=tuple(dict.fromkeys(mounts)),
            is_usb=is_usb,
            is_removable=is_rm,
            is_system_or_boot=is_system,
            read_only=read_only,
        ))
    return sticks


def parse_macos_disk_infos(infos: list[dict]) -> list[UsbStick]:
    """Filter `diskutil info -plist` dicts to ONLY safe external physical USB disks."""
    sticks: list[UsbStick] = []
    for info in infos:
        if not isinstance(info, dict):
            continue
        ident = str(info.get("DeviceIdentifier") or "")
        dev_path = f"/dev/{ident}" if ident and not ident.startswith("/dev/") else ident
        if not MACOS_DEV_RE.fullmatch(dev_path):
            continue
        is_whole = bool(info.get("Whole", False))
        internal = bool(info.get("Internal", True))
        protocol = str(info.get("BusProtocol") or info.get("Protocol") or "").upper()
        virt_phys = str(info.get("VirtualOrPhysical") or "").lower()
        writable = bool(info.get("Writable", not info.get("ReadOnly", True)))
        size = int(info.get("TotalSize") or info.get("Size") or 0)
        mount = str(info.get("MountPoint") or "")
        mounts = [str(m) for m in (info.get("ChildMountPoints") or ()) if m]
        if mount:
            mounts.append(mount)
        labels = [str(l) for l in (info.get("ChildLabels") or ()) if l]
        if info.get("VolumeName"):
            labels.append(str(info["VolumeName"]))
        is_system = (
            internal
            or any(m in _MACOS_FORBIDDEN_MOUNTS or m.startswith("/System/") for m in mounts)
        )
        is_usb = protocol == "USB"
        is_removable = (not internal) and virt_phys == "physical"
        if not (is_whole and is_usb and is_removable and writable and not is_system and size >= MIN_STICK_BYTES):
            continue
        sticks.append(UsbStick(
            id=dev_path,
            model=str(info.get("MediaName") or info.get("IORegistryEntryName") or "").strip(),
            vendor="",
            serial=str(info.get("DiskUUID") or info.get("DeviceNode") or "").strip(),
            size_bytes=size,
            labels=tuple(dict.fromkeys(labels)),
            mountpoints=tuple(dict.fromkeys(mounts)),
            is_usb=is_usb,
            is_removable=is_removable,
            is_system_or_boot=is_system,
            read_only=not writable,
        ))
    return sticks


def parse_windows_disks_json(raw: str) -> list[UsbStick]:
    """Parse PowerShell `Get-Disk` JSON output and return ONLY safe USB disks."""
    try:
        data = json.loads(raw)
    except ValueError:
        return []
    if isinstance(data, dict):
        data = [data]
    sticks: list[UsbStick] = []
    for disk in data:
        if not isinstance(disk, dict):
            continue
        num = disk.get("Number")
        if not isinstance(num, int) or num <= 0:
            continue
        dev_path = rf"\\.\PhysicalDrive{num}"
        if not WINDOWS_DEV_RE.fullmatch(dev_path):
            continue
        bus = str(disk.get("BusType") or "").upper()
        is_usb = bus == "USB"
        is_boot = _truthy(disk.get("IsBoot"))
        is_sys = _truthy(disk.get("IsSystem"))
        is_offline = _truthy(disk.get("IsOffline"))
        is_ro = _truthy(disk.get("IsReadOnly"))
        size = int(disk.get("Size") or 0)
        drive_letters = [str(x).upper().rstrip(":\\") for x in (disk.get("DriveLetters") or ()) if x]
        is_system = is_boot or is_sys or ("C" in drive_letters)
        labels = [str(x) for x in (disk.get("Labels") or ()) if x]
        if not (is_usb and not is_offline and not is_ro and not is_system and size >= MIN_STICK_BYTES):
            continue
        sticks.append(UsbStick(
            id=dev_path,
            model=str(disk.get("Model") or disk.get("FriendlyName") or "").strip(),
            vendor=str(disk.get("Manufacturer") or "").strip(),
            serial=str(disk.get("SerialNumber") or disk.get("UniqueId") or "").strip(),
            size_bytes=size,
            labels=tuple(dict.fromkeys(labels)),
            mountpoints=tuple(f"{d}:\\" for d in drive_letters),
            is_usb=is_usb,
            is_removable=is_usb,
            is_system_or_boot=is_system,
            read_only=is_ro,
        ))
    return sticks


def list_sticks() -> list[UsbStick]:
    """Return all host-attached USB sticks that pass every safety guard."""
    if sys.platform == "win32":
        ps = (
            "Get-Disk -ErrorAction SilentlyContinue | ForEach-Object { "
            "$p = @(Get-Partition -DiskNumber $_.Number -ErrorAction SilentlyContinue); "
            "$v = @($p | Get-Volume -ErrorAction SilentlyContinue); "
            "[PSCustomObject]@{ "
            "Number=$_.Number; BusType=[string]$_.BusType; IsBoot=$_.IsBoot; IsSystem=$_.IsSystem; "
            "IsOffline=$_.IsOffline; IsReadOnly=$_.IsReadOnly; Size=$_.Size; "
            "Model=$_.Model; FriendlyName=$_.FriendlyName; Manufacturer=$_.Manufacturer; "
            "SerialNumber=$_.SerialNumber; UniqueId=$_.UniqueId; "
            "DriveLetters=@($p | Where-Object {$_.DriveLetter} | ForEach-Object {[string]$_.DriveLetter}); "
            "Labels=@($v | Where-Object {$_.FileSystemLabel} | ForEach-Object {[string]$_.FileSystemLabel}) "
            "} } | ConvertTo-Json -Depth 3"
        )
        try:
            res = subprocess.run(["powershell", "-NoProfile", "-Command", ps], capture_output=True, text=True, timeout=10)
            if res.returncode == 0 and res.stdout.strip():
                return parse_windows_disks_json(res.stdout)
        except (OSError, subprocess.TimeoutExpired):
            return []
        return []

    if sys.platform == "darwin":
        try:
            res = subprocess.run(["diskutil", "list", "-plist"], capture_output=True, timeout=10)
            if res.returncode != 0 or not res.stdout:
                return []
            plist = plistlib.loads(res.stdout)
        except (OSError, subprocess.TimeoutExpired, plistlib.InvalidFileException):
            return []
        infos: list[dict] = []
        for entry in plist.get("AllDisksAndPartitions") or ():
            ident = str(entry.get("DeviceIdentifier") or "")
            if not ident or ident == "disk0":
                continue
            try:
                ires = subprocess.run(["diskutil", "info", "-plist", ident], capture_output=True, timeout=5)
                if ires.returncode != 0 or not ires.stdout:
                    continue
                info = plistlib.loads(ires.stdout)
            except (OSError, subprocess.TimeoutExpired, plistlib.InvalidFileException):
                continue
            children = entry.get("Partitions") or ()
            info["ChildMountPoints"] = [c.get("MountPoint") for c in children if c.get("MountPoint")]
            info["ChildLabels"] = [c.get("VolumeName") for c in children if c.get("VolumeName")]
            infos.append(info)
        return parse_macos_disk_infos(infos)

    try:
        res = subprocess.run(
            ["lsblk", "-J", "-b", "-o", "NAME,TYPE,TRAN,RM,HOTPLUG,SIZE,MODEL,VENDOR,SERIAL,MOUNTPOINTS,LABEL,RO"],
            capture_output=True, text=True, timeout=10,
        )
        if res.returncode == 0 and res.stdout.strip():
            return parse_linux_lsblk(res.stdout)
    except (OSError, subprocess.TimeoutExpired):
        return []
    return []


def find_mke2fs() -> pathlib.Path | None:
    """Locate mke2fs / mkfs.ext4 (bundled first, then PATH / standard locations)."""
    names = ("mke2fs.exe",) if sys.platform == "win32" else ("mke2fs", "mkfs.ext4")
    candidates: list[pathlib.Path] = []
    for base in (_HERE / "bin" / "e2fsprogs", _REPO / "e2fsprogs"):
        for name in names:
            candidates.append(base / name)
    for name in names:
        found = shutil.which(name)
        if found:
            candidates.append(pathlib.Path(found))
    if sys.platform == "darwin":
        candidates.extend([
            pathlib.Path("/opt/homebrew/opt/e2fsprogs/sbin/mke2fs"),
            pathlib.Path("/usr/local/opt/e2fsprogs/sbin/mke2fs"),
        ])
    elif sys.platform != "win32":
        candidates.extend([
            pathlib.Path("/sbin/mke2fs"),
            pathlib.Path("/usr/sbin/mke2fs"),
            pathlib.Path("/sbin/mkfs.ext4"),
            pathlib.Path("/usr/sbin/mkfs.ext4"),
        ])
    return next((p for p in candidates if p.is_file()), None)


def default_kernel6_dir() -> pathlib.Path:
    for candidate in (_REPO / "build" / "output" / "kernel6", _REPO / "kernel6"):
        if candidate.is_dir():
            return candidate
    return _REPO / "build" / "output" / "kernel6"


def stage_usb_boot_tree(
    staging_dir: pathlib.Path,
    *,
    system: str,
    kernel: pathlib.Path,
    rootfs: pathlib.Path,
    kpkgs: list[pathlib.Path] = (),
    upper_tar: pathlib.Path | None = None,
    cache_tar: pathlib.Path | None = None,
    pskeys: list[pathlib.Path] = (),
) -> pathlib.Path:
    """Build the complete /harmony/ directory tree on the host using only plain regular files."""
    if not valid_system_name(system):
        raise ValueError(f"bad system name {system!r}")
    harmony = staging_dir / "harmony"
    sys_dir = harmony / system
    seed_dir = sys_dir / ".seed"
    for d in (sys_dir / "data" / "upper", sys_dir / "data" / "work", sys_dir / "cache" / "kernel6", seed_dir):
        d.mkdir(parents=True, exist_ok=True)
    (harmony / "boot.env").write_text(f"hng_system={system}\n", encoding="utf-8")
    shutil.copy2(kernel, sys_dir / "uImage")
    shutil.copy2(rootfs, sys_dir / "rootfs.sqfs")
    if upper_tar and upper_tar.is_file():
        shutil.copy2(upper_tar, seed_dir / "upper.tar.gz")
    if cache_tar and cache_tar.is_file():
        shutil.copy2(cache_tar, seed_dir / "cache.tar.gz")
    if pskeys:
        fw_dir = seed_dir / "firmware"
        fw_dir.mkdir(parents=True, exist_ok=True)
        for psr in pskeys:
            if psr.is_file():
                shutil.copy2(psr, fw_dir / psr.name)
    if kpkgs:
        kpkg_dir = seed_dir / "kpkg"
        kpkg_dir.mkdir(parents=True, exist_ok=True)
        for pkg in kpkgs:
            if pkg.is_file():
                shutil.copy2(pkg, kpkg_dir / pkg.name)
    return staging_dir


def verify_stick_unchanged(stick: UsbStick, *, current: list[UsbStick] | None = None) -> UsbStick:
    """Re-verify the target stick immediately before formatting (guards against renumbering/swaps)."""
    live = list_sticks() if current is None else current
    match = next((s for s in live if s.id == stick.id), None)
    if match is None:
        raise RuntimeError(f"{stick.id} is no longer present or no longer passes USB safety checks")
    if not (match.is_usb and match.is_removable and not match.is_system_or_boot and not match.read_only):
        raise RuntimeError(f"{stick.id} failed USB safety re-check")
    if stick.serial and match.serial and stick.serial != match.serial:
        raise RuntimeError(f"{stick.id} serial changed ({stick.serial!r} -> {match.serial!r}): aborting format")
    if match.size_bytes != stick.size_bytes:
        raise RuntimeError(f"{stick.id} size changed ({stick.size_bytes} -> {match.size_bytes}): aborting format")
    return match


def mke2fs_config(mke2fs: pathlib.Path) -> pathlib.Path | None:
    """Return mke2fs.conf bundled next to mke2fs (Android SDK Platform-Tools), if present."""
    conf = mke2fs.parent / "mke2fs.conf"
    return conf if conf.is_file() else None


def mke2fs_command(mke2fs: pathlib.Path, staging_dir: pathlib.Path, target: str) -> list[str]:
    """Build mke2fs invocation compatible with U-Boot-NG and Linux 6.18."""
    # Bundled Platform-Tools mke2fs.conf already omits metadata_csum/metadata_csum_seed;
    # system e2fsprogs 1.47+ enables metadata_csum_seed by default, so disable it explicitly.
    extra = [] if mke2fs_config(mke2fs) else ["-O", "^metadata_csum_seed"]
    return [
        str(mke2fs),
        "-F",
        "-q",
        "-t", "ext4",
        *extra,
        "-L", "HARMONYNG",
        "-m", "0",
        "-d", str(staging_dir),
        target,
    ]


def _run_linux_format(stick: UsbStick, staging_dir: pathlib.Path, mke2fs: pathlib.Path) -> None:
    dev_name = pathlib.Path(stick.id).name
    conf = mke2fs_config(mke2fs)
    env_prefix = f"MKE2FS_CONFIG={shlex.quote(str(conf))} " if conf else ""
    mkfs_cmd = env_prefix + " ".join(shlex.quote(c) for c in mke2fs_command(mke2fs, staging_dir, stick.id))
    # Re-verify USB bus + removable inside the elevated shell right before touching the block device
    shell_script = (
        f"set -e; "
        f"readlink -f /sys/block/{shlex.quote(dev_name)} | grep -q '/usb'; "
        f"[ \"$(cat /sys/block/{shlex.quote(dev_name)}/removable)\" = '1' ] || "
        f"lsblk -dno TRAN {shlex.quote(stick.id)} | grep -qx 'usb'; "
        f"for p in {shlex.quote(stick.id)}*; do "
        f"[ -b \"$p\" ] && umount \"$p\" 2>/dev/null || true; "
        f"done; "
        f"dd if=/dev/zero of={shlex.quote(stick.id)} bs=1048576 count=2 2>/dev/null || true; "
        f"{mkfs_cmd}; "
        f"sync"
    )
    if os.geteuid() == 0:
        cmd = ["sh", "-c", shell_script]
    elif shutil.which("pkexec"):
        cmd = ["pkexec", "sh", "-c", shell_script]
    else:
        cmd = ["sudo", "sh", "-c", shell_script]
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.returncode != 0:
        raise RuntimeError(res.stderr.strip() or res.stdout.strip() or f"format failed (exit {res.returncode})")


def _run_macos_format(stick: UsbStick, staging_dir: pathlib.Path, mke2fs: pathlib.Path) -> None:
    raw_dev = stick.id.replace("/dev/disk", "/dev/rdisk", 1)
    conf = mke2fs_config(mke2fs)
    env_prefix = f"MKE2FS_CONFIG={shlex.quote(str(conf))} " if conf else ""
    mkfs_cmd = env_prefix + " ".join(shlex.quote(c) for c in mke2fs_command(mke2fs, staging_dir, raw_dev))
    shell_script = (
        f"set -e; "
        f"diskutil unmountDisk {shlex.quote(stick.id)}; "
        f"{mkfs_cmd}; "
        f"sync; "
        f"diskutil eject {shlex.quote(stick.id)} || true"
    )
    osa = f'do shell script {json.dumps(shell_script)} with administrator privileges'
    res = subprocess.run(["osascript", "-e", osa], capture_output=True, text=True)
    if res.returncode != 0:
        raise RuntimeError(res.stderr.strip() or res.stdout.strip() or f"format failed (exit {res.returncode})")


def _ps_quote(value: str) -> str:
    """Single-quote a string for PowerShell, escaping embedded apostrophes."""
    return "'" + value.replace("'", "''") + "'"


def _windows_write_script() -> str:
    """PowerShell script that safely writes an ext4 image to a raw USB disk via Win32 CreateFileW.

    .NET Framework's FileStream refuses \\\\.\\PhysicalDriveN paths directly, so we open a
    SafeFileHandle with CreateFileW BEFORE erasing anything, skip Clear-Disk when the stick is
    already RAW (no partition table), and stream the image in 1 MiB aligned chunks.
    """
    return """param(
    [Parameter(Mandatory=$true)][int]$DiskNumber,
    [Parameter(Mandatory=$true)][string]$DevicePath,
    [Parameter(Mandatory=$true)][string]$ImagePath,
    [Parameter(Mandatory=$true)][long]$ExpectedSize,
    [string]$ExpectedSerial = ''
)
$ErrorActionPreference = 'Stop'

Add-Type -TypeDefinition @"
using System;
using System.IO;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;
public static class RawDisk {
    const uint GENERIC_WRITE = 0x40000000;
    const uint FILE_SHARE_READ = 1;
    const uint FILE_SHARE_WRITE = 2;
    const uint OPEN_EXISTING = 3;
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern SafeFileHandle CreateFileW(
        string lpFileName, uint dwDesiredAccess, uint dwShareMode,
        IntPtr lpSecurityAttributes, uint dwCreationDisposition,
        uint dwFlagsAndAttributes, IntPtr hTemplateFile);
    public static FileStream OpenWrite(string path) {
        SafeFileHandle h = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, IntPtr.Zero, OPEN_EXISTING, 0, IntPtr.Zero);
        if (h.IsInvalid) { throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error(), "Cannot open raw device " + path); }
        return new FileStream(h, FileAccess.Write, 1048576, false);
    }
}
"@

$d = Get-Disk -Number $DiskNumber
if ($d.BusType -ne 'USB' -or $d.IsBoot -or $d.IsSystem -or $d.IsReadOnly) {
    throw "Refusing non-USB, read-only, or system disk $DiskNumber"
}
if ([long]$d.Size -ne $ExpectedSize) {
    throw "Disk $DiskNumber size changed ($($d.Size) != $ExpectedSize)"
}
if ($ExpectedSerial -and $d.SerialNumber -and ($d.SerialNumber.Trim() -ne $ExpectedSerial.Trim())) {
    throw "Disk $DiskNumber serial changed"
}

# Verify raw device handle can be opened BEFORE erasing the disk.
$probe = [RawDisk]::OpenWrite($DevicePath)
$probe.Dispose()

if ($d.PartitionStyle -ne 'RAW') {
    Clear-Disk -Number $DiskNumber -RemoveData -RemoveOEM -Confirm:$false
}

$out = [RawDisk]::OpenWrite($DevicePath)
$in = [System.IO.File]::OpenRead($ImagePath)
try {
    $buf = New-Object byte[] 1048576
    while (($n = $in.Read($buf, 0, $buf.Length)) -gt 0) {
        if ($n -lt $buf.Length) {
            # Sector-aligned tail write for raw block devices
            $pad = [int]([Math]::Ceiling($n / 512.0) * 512)
            $tail = New-Object byte[] $pad
            [Array]::Copy($buf, 0, $tail, 0, $n)
            $out.Write($tail, 0, $pad)
        } else {
            $out.Write($buf, 0, $n)
        }
    }
    $out.Flush()
} finally {
    $in.Dispose()
    $out.Dispose()
}
"""


def _run_windows_format(stick: UsbStick, staging_dir: pathlib.Path, mke2fs: pathlib.Path) -> None:
    """Create ext4 filesystem image via mke2fs.exe -d and write it to the verified PhysicalDrive."""
    disk_num = int(stick.id.rsplit("PhysicalDrive", 1)[1])
    img_path = staging_dir.parent / "harmony-usb.ext4"
    ps_path = staging_dir.parent / "write-usb-stick.ps1"
    # Size image to staged payload + 256 MiB headroom (capped below stick capacity)
    used_bytes = sum(p.stat().st_size for p in staging_dir.rglob("*") if p.is_file())
    target_bytes = min(stick.size_bytes, max(512 * 1024 * 1024, used_bytes + 256 * 1024 * 1024))
    blocks_1k = target_bytes // 1024
    cmd = [*mke2fs_command(mke2fs, staging_dir, str(img_path)), str(blocks_1k)]
    conf = mke2fs_config(mke2fs)
    env = {**os.environ, "MKE2FS_CONFIG": str(conf)} if conf else None
    res = subprocess.run(cmd, capture_output=True, text=True, env=env)
    if res.returncode != 0:
        raise RuntimeError(res.stderr.strip() or res.stdout.strip() or f"mke2fs failed (exit {res.returncode})")
    try:
        ps_path.write_text(_windows_write_script(), encoding="utf-8")
        # With -File, powershell.exe takes its arguments literally: only double quotes group a path
        # with spaces there, single quotes would become part of it.
        arg_list = subprocess.list2cmdline([
            "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(ps_path),
            "-DiskNumber", str(disk_num),
            "-DevicePath", stick.id,
            "-ImagePath", str(img_path),
            "-ExpectedSize", str(stick.size_bytes),
            *(["-ExpectedSerial", stick.serial] if stick.serial else []),
        ])
        elev = (
            "$ErrorActionPreference='Stop'; "
            f"$p = Start-Process powershell.exe -Verb RunAs -Wait -PassThru -ArgumentList {_ps_quote(arg_list)}; "
            "exit $p.ExitCode"
        )
        wres = subprocess.run(["powershell.exe", "-NoProfile", "-Command", elev], capture_output=True, text=True)
    finally:
        for tmp in (img_path, ps_path):
            try:
                tmp.unlink(missing_ok=True)
            except OSError:
                pass
    if wres.returncode != 0:
        raise RuntimeError(wres.stderr.strip() or wres.stdout.strip() or f"write failed (exit {wres.returncode})")


def format_and_write(stick: UsbStick, staging_dir: pathlib.Path, mke2fs: pathlib.Path | None = None) -> None:
    """Re-verify the stick, format ext4 HARMONYNG with staging_dir contents, and sync/eject."""
    verified = verify_stick_unchanged(stick)
    tool = mke2fs or find_mke2fs()
    if tool is None:
        raise RuntimeError("mke2fs (e2fsprogs) is not installed on this computer")
    if sys.platform == "win32":
        _run_windows_format(verified, staging_dir, tool)
    elif sys.platform == "darwin":
        _run_macos_format(verified, staging_dir, tool)
    else:
        _run_linux_format(verified, staging_dir, tool)
