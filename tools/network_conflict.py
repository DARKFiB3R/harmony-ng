#!/usr/bin/env python3
"""Cross-platform detection of host network conflicts with Harmony USB subnets.

Harmony screen remotes use 192.168.2.0/24 on USB (remote at 192.168.2.1).
Harmony Hubs on Linux 6.18 use 192.168.7.0/24 on USB (Hub at 192.168.7.1, host at 192.168.7.2).

When a host Wi-Fi, Ethernet, VPN, or virtual interface overlaps one of those subnets, traffic to
the device over USB gets routed to the wrong interface. This helper distinguishes real USB gadget
adapters from regular host interfaces, reports conflicts, and waits for an actual network state
change before the installer retries the device.
"""

from __future__ import annotations

import dataclasses
import ipaddress
import json
import pathlib
import re
import subprocess
import sys
import time
from collections.abc import Callable

HERE = pathlib.Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.append(str(HERE))
import usb_state  # noqa: E402

REMOTE_USB_SUBNET = "192.168.2.0/24"
HUB_USB_SUBNET = "192.168.7.0/24"

# Linux gadget USB IDs (remote RNDIS + Hub CDC/ECM/RNDIS gadget)
GADGET_VID_PIDS = frozenset({
    *usb_state.RNDIS_VID_PIDS,
    (0x046D, 0xC129),  # Logitech Harmony Hub
    (0x1D6B, 0x0104),  # Linux Foundation Multifunction Composite Gadget
    (0x1D6B, 0x0103),  # Linux Foundation Ethernet/RNDIS Gadget
})

_GADGET_DRIVERS = ("rndis_host", "cdc_ether", "cdc_ncm", "g_ether")
_MACOS_GADGET_SERVICES = frozenset({
    *usb_state.MACOS_NETWORK_SERVICES,
    "Harmony Hub",
    "USB Ethernet Gadget",
})


@dataclasses.dataclass(frozen=True)
class NetInterface:
    """An active IPv4 address assigned to a host network interface."""
    name: str
    ip: str
    prefix_len: int = 24
    is_usb_gadget: bool = False

    @property
    def network(self) -> ipaddress.IPv4Network:
        return ipaddress.IPv4Interface(f"{self.ip}/{self.prefix_len}").network

    def describe(self) -> str:
        return f"{self.name} ({self.ip}/{self.prefix_len})"


def _is_usable_ipv4(ip: str) -> bool:
    try:
        addr = ipaddress.IPv4Address(ip)
    except ipaddress.AddressValueError:
        return False
    return not addr.is_loopback and not addr.is_link_local and not addr.is_unspecified


def _is_linux_gadget(ifname: str, net_dir: pathlib.Path = pathlib.Path("/sys/class/net")) -> bool:
    if_path = net_dir / ifname
    if not if_path.exists():
        return False
    ids = usb_state._linux_usb_ids(if_path)
    if ids is not None:
        return ids in GADGET_VID_PIDS
    driver_link = if_path / "device" / "driver"
    if driver_link.is_symlink() or driver_link.exists():
        try:
            driver = driver_link.resolve().name.lower()
            if any(g in driver for g in _GADGET_DRIVERS):
                # Only treat generic CDC drivers as gadget when interface is NOT a dongle/dock
                return "rndis" in driver or "g_ether" in driver
        except OSError:
            pass
    return False


def _parse_linux_ip_json(raw: str, net_dir: pathlib.Path = pathlib.Path("/sys/class/net")) -> list[NetInterface]:
    try:
        data = json.loads(raw)
    except ValueError:
        return []
    out: list[NetInterface] = []
    for entry in data:
        if not isinstance(entry, dict):
            continue
        ifname = str(entry.get("ifname") or "")
        if not ifname or ifname == "lo":
            continue
        flags = set(entry.get("flags") or ())
        if flags and "UP" not in flags and entry.get("operstate") not in ("UP", "UNKNOWN"):
            continue
        gadget = _is_linux_gadget(ifname, net_dir=net_dir)
        for addr in entry.get("addr_info") or ():
            if addr.get("family") != "inet":
                continue
            ip = str(addr.get("local") or "")
            if not _is_usable_ipv4(ip):
                continue
            prefix = int(addr.get("prefixlen") or 24)
            out.append(NetInterface(name=ifname, ip=ip, prefix_len=prefix, is_usb_gadget=gadget))
    return out


def _parse_windows_json(raw: str) -> list[NetInterface]:
    try:
        data = json.loads(raw)
    except ValueError:
        return []
    adapters = data.get("Adapters") or []
    if isinstance(adapters, dict):
        adapters = [adapters]
    ips = data.get("IPs") or []
    if isinstance(ips, dict):
        ips = [ips]
    by_alias = {str(ad.get("Name") or ""): ad for ad in adapters if isinstance(ad, dict)}
    out: list[NetInterface] = []
    for entry in ips:
        if not isinstance(entry, dict):
            continue
        alias = str(entry.get("InterfaceAlias") or "")
        ip = str(entry.get("IPAddress") or "")
        if not alias or not _is_usable_ipv4(ip):
            continue
        ad = by_alias.get(alias) or {}
        if ad and ad.get("Status") not in (None, "Up"):
            continue
        pnp_id = str(ad.get("PnPDeviceID") or "")
        ids = usb_state._vid_pid(pnp_id)
        gadget = ids in GADGET_VID_PIDS if ids is not None else False
        prefix = int(entry.get("PrefixLength") or 24)
        out.append(NetInterface(name=alias, ip=ip, prefix_len=prefix, is_usb_gadget=gadget))
    return out


def _netmask_to_prefix(mask: str) -> int:
    if mask.startswith("0x") or mask.startswith("0X"):
        try:
            bits = int(mask, 16)
            return bin(bits).count("1")
        except ValueError:
            return 24
    try:
        return ipaddress.IPv4Network(f"0.0.0.0/{mask}").prefixlen
    except ValueError:
        return 24


def _parse_macos_ifconfig(raw: str, gadget_ifaces: set[str] | None = None) -> list[NetInterface]:
    gadget_ifaces = gadget_ifaces or set()
    out: list[NetInterface] = []
    current = ""
    for line in raw.splitlines():
        if line and not line[0].isspace():
            current = line.split(":", 1)[0].strip()
            continue
        if not current or current == "lo0":
            continue
        m = re.search(r"\binet\s+(\d{1,3}(?:\.\d{1,3}){3})\s+netmask\s+(\S+)", line)
        if not m:
            continue
        ip, mask = m.group(1), m.group(2)
        if not _is_usable_ipv4(ip):
            continue
        out.append(NetInterface(
            name=current,
            ip=ip,
            prefix_len=_netmask_to_prefix(mask),
            is_usb_gadget=current in gadget_ifaces,
        ))
    return out


def _macos_gadget_ifaces() -> set[str]:
    """Map macOS gadget network services to BSD device names (enX)."""
    try:
        ports_res = subprocess.run(
            ["networksetup", "-listallhardwareports"],
            capture_output=True, text=True, timeout=3,
        )
        if ports_res.returncode != 0:
            return set()
    except OSError:
        return set()
    found: set[str] = set()
    port_name = ""
    for line in ports_res.stdout.splitlines():
        if line.startswith("Hardware Port:"):
            port_name = line.split(":", 1)[1].strip()
        elif line.startswith("Device:") and port_name in _MACOS_GADGET_SERVICES:
            found.add(line.split(":", 1)[1].strip())
    return found


def list_interfaces() -> list[NetInterface]:
    """Enumerate active non-loopback, non-link-local IPv4 interfaces on this computer."""
    if sys.platform == "win32":
        ps = (
            "$adapters = Get-NetAdapter -ErrorAction SilentlyContinue | "
            "Select-Object Name, Status, PnPDeviceID; "
            "$ips = Get-NetIPAddress -AddressFamily IPv4 -ErrorAction SilentlyContinue | "
            "Select-Object InterfaceAlias, IPAddress, PrefixLength; "
            "@{ Adapters = @($adapters); IPs = @($ips) } | ConvertTo-Json -Depth 3"
        )
        try:
            res = subprocess.run(
                ["powershell", "-NoProfile", "-Command", ps],
                capture_output=True, text=True, timeout=8,
            )
            if res.returncode == 0 and res.stdout.strip():
                return _parse_windows_json(res.stdout)
        except (OSError, subprocess.TimeoutExpired):
            pass
    elif sys.platform == "darwin":
        try:
            res = subprocess.run(["ifconfig"], capture_output=True, text=True, timeout=4)
            if res.returncode == 0 and res.stdout:
                return _parse_macos_ifconfig(res.stdout, _macos_gadget_ifaces())
        except (OSError, subprocess.TimeoutExpired):
            pass
    else:
        try:
            res = subprocess.run(["ip", "-j", "addr", "show"], capture_output=True, text=True, timeout=4)
            if res.returncode == 0 and res.stdout.strip():
                return _parse_linux_ip_json(res.stdout)
        except (OSError, subprocess.TimeoutExpired):
            pass

    # root_hub_usb is not shipped in the remote release bundle; only use it when present.
    try:
        import root_hub_usb
    except ImportError:
        return []
    return [
        NetInterface(name="network", ip=ip, prefix_len=24, is_usb_gadget=False)
        for ip in root_hub_usb.local_ipv4_addresses()
        if _is_usable_ipv4(ip)
    ]


def find_conflicts(target_cidr: str, ifaces: list[NetInterface] | None = None) -> list[NetInterface]:
    """Return non-gadget interfaces whose subnet conflicts with target_cidr.

    Only networks at least as specific as target_cidr (prefix >= target.prefixlen, e.g. /24 or
    longer) are reported: a wider route such as 192.168.0.0/16 loses to the USB gadget's /24 route.
    """
    target = ipaddress.IPv4Network(target_cidr, strict=False)
    items = list_interfaces() if ifaces is None else ifaces
    return [
        iface for iface in items
        if not iface.is_usb_gadget
        and _is_usable_ipv4(iface.ip)
        and iface.prefix_len >= target.prefixlen
        and iface.network.overlaps(target)
    ]


def non_gadget_interfaces(ifaces: list[NetInterface] | None = None) -> list[NetInterface]:
    """Return active non-gadget IPv4 interfaces."""
    items = list_interfaces() if ifaces is None else ifaces
    return [iface for iface in items if not iface.is_usb_gadget and _is_usable_ipv4(iface.ip)]


def network_signature(ifaces: list[NetInterface] | None = None) -> tuple[tuple[str, str, int], ...]:
    """Comparable snapshot of active non-gadget IPv4 interfaces."""
    return tuple(sorted((i.name, i.ip, i.prefix_len) for i in non_gadget_interfaces(ifaces)))


def format_conflicts(conflicts: list[NetInterface]) -> str:
    """Short human-readable summary of conflicting interfaces."""
    return ", ".join(iface.describe() for iface in conflicts)


def wait_for_network_change(
    previous_sig: tuple[tuple[str, str, int], ...],
    *,
    until_clear: str | None = None,
    until_connected: bool = False,
    timeout_s: float = 180.0,
    poll_s: float = 1.0,
    on_tick: Callable[[int, int], None] | None = None,
    probe: Callable[[], list[NetInterface]] = list_interfaces,
    sleep: Callable[[float], None] = time.sleep,
    clock: Callable[[], float] = time.monotonic,
) -> tuple[bool, list[NetInterface]]:
    """Wait until host network state actually changes and satisfies the requested condition.

    - until_clear: conflicting subnet CIDR that must have zero non-gadget overlaps.
    - until_connected: wait until at least one non-gadget IPv4 interface is present.
    Never returns True while the conflicting state matches previous_sig unchanged.
    """
    start = clock()
    limit = max(1, int(timeout_s))
    last_tick = -1
    while True:
        ifaces = probe()
        sig = network_signature(ifaces)
        elapsed = max(0, int(clock() - start))
        if elapsed != last_tick and on_tick is not None:
            on_tick(elapsed, limit)
            last_tick = elapsed
        changed = sig != previous_sig
        if until_clear is not None:
            if not find_conflicts(until_clear, ifaces) and changed:
                return True, ifaces
        elif until_connected:
            if non_gadget_interfaces(ifaces) and changed:
                return True, ifaces
        elif changed:
            return True, ifaces
        if clock() - start >= timeout_s:
            return False, ifaces
        sleep(poll_s)
