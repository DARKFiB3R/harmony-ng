#!/usr/bin/env python3
"""Tests for tools/network_conflict.py."""

from __future__ import annotations

import json
import pathlib
import sys
import tempfile
import unittest

REPO = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))

import network_conflict as nc  # noqa: E402


class NetworkConflictTests(unittest.TestCase):
    def test_find_conflicts_detects_exact_and_more_specific_subnets_only(self):
        ifaces = [
            nc.NetInterface("wlan0", "192.168.1.50", 24, False),
            nc.NetInterface("eth0", "192.168.7.42", 24, False),
            nc.NetInterface("tun0", "192.168.2.10", 25, False),
            nc.NetInterface("vpn0", "192.168.0.10", 16, False),  # wider: USB /24 wins
            nc.NetInterface("vpn1", "192.168.2.10", 23, False),  # wider: USB /24 wins
            nc.NetInterface("usb0", "192.168.7.2", 24, True),
            nc.NetInterface("usb1", "192.168.2.2", 24, True),
            nc.NetInterface("eth1", "169.254.1.2", 16, False),
        ]
        self.assertEqual([i.name for i in nc.find_conflicts(nc.HUB_USB_SUBNET, ifaces)], ["eth0"])
        self.assertEqual([i.name for i in nc.find_conflicts(nc.REMOTE_USB_SUBNET, ifaces)], ["tun0"])

    def test_imports_without_root_hub_usb_for_remote_bundle(self):
        import builtins
        import importlib
        from unittest import mock

        real_import = builtins.__import__

        def block_root_hub_usb(name, *args, **kwargs):
            if name == "root_hub_usb":
                raise ImportError("not in remote bundle")
            return real_import(name, *args, **kwargs)

        with mock.patch.object(builtins, "__import__", side_effect=block_root_hub_usb):
            reloaded = importlib.reload(nc)
            with mock.patch.object(reloaded.subprocess, "run", side_effect=OSError("no tool")):
                self.assertEqual(reloaded.list_interfaces(), [])
        importlib.reload(nc)

    def test_parse_linux_ip_json_skips_down_and_marks_gadget(self):
        with tempfile.TemporaryDirectory() as td:
            net_dir = pathlib.Path(td)
            gadget = net_dir / "usb0" / "device"
            gadget.mkdir(parents=True)
            (gadget / "idVendor").write_text("046d\n")
            (gadget / "idProduct").write_text("c12b\n")
            raw = json.dumps([
                {"ifname": "lo", "flags": ["UP"], "addr_info": [{"family": "inet", "local": "127.0.0.1", "prefixlen": 8}]},
                {"ifname": "usb0", "flags": ["UP"], "addr_info": [{"family": "inet", "local": "192.168.2.2", "prefixlen": 24}]},
                {"ifname": "wlan0", "flags": ["UP"], "addr_info": [{"family": "inet", "local": "192.168.2.100", "prefixlen": 24}]},
                {"ifname": "eth0", "flags": ["DOWN"], "operstate": "DOWN", "addr_info": [{"family": "inet", "local": "192.168.7.10", "prefixlen": 24}]},
            ])
            parsed = nc._parse_linux_ip_json(raw, net_dir=net_dir)
            self.assertEqual(
                [(i.name, i.ip, i.is_usb_gadget) for i in parsed],
                [("usb0", "192.168.2.2", True), ("wlan0", "192.168.2.100", False)],
            )

    def test_parse_windows_json_marks_hub_and_remote_gadgets(self):
        raw = json.dumps({
            "Adapters": [
                {"Name": "Ethernet 2", "Status": "Up", "PnPDeviceID": r"USB\VID_0525&PID_A4A2&MI_00\1"},
                {"Name": "Wi-Fi", "Status": "Up", "PnPDeviceID": r"PCI\VEN_8086&DEV_2723\1"},
                {"Name": "Ethernet", "Status": "Disconnected", "PnPDeviceID": r"PCI\VEN_10EC\1"},
            ],
            "IPs": [
                {"InterfaceAlias": "Ethernet 2", "IPAddress": "192.168.7.2", "PrefixLength": 24},
                {"InterfaceAlias": "Wi-Fi", "IPAddress": "192.168.7.50", "PrefixLength": 24},
                {"InterfaceAlias": "Ethernet", "IPAddress": "192.168.2.50", "PrefixLength": 24},
            ],
        })
        parsed = nc._parse_windows_json(raw)
        self.assertEqual(
            [(i.name, i.ip, i.is_usb_gadget) for i in parsed],
            [("Ethernet 2", "192.168.7.2", True), ("Wi-Fi", "192.168.7.50", False)],
        )

    def test_parse_macos_ifconfig(self):
        raw = (
            "lo0: flags=8049<UP,LOOPBACK>\n"
            "\tinet 127.0.0.1 netmask 0xff000000\n"
            "en0: flags=8863<UP,BROADCAST>\n"
            "\tinet 192.168.2.55 netmask 0xffffff00 broadcast 192.168.2.255\n"
            "en5: flags=8863<UP,BROADCAST>\n"
            "\tinet 192.168.2.2 netmask 0xffffff00 broadcast 192.168.2.255\n"
        )
        parsed = nc._parse_macos_ifconfig(raw, gadget_ifaces={"en5"})
        self.assertEqual(
            [(i.name, i.ip, i.prefix_len, i.is_usb_gadget) for i in parsed],
            [("en0", "192.168.2.55", 24, False), ("en5", "192.168.2.2", 24, True)],
        )

    def test_wait_for_network_change_waits_until_conflict_clears(self):
        conflict = [nc.NetInterface("wlan0", "192.168.2.10", 24, False)]
        cleared: list[nc.NetInterface] = []
        seq = iter([conflict, conflict, cleared])
        now = [0.0]
        ticks: list[tuple[int, int]] = []

        ok, final = nc.wait_for_network_change(
            nc.network_signature(conflict),
            until_clear=nc.REMOTE_USB_SUBNET,
            timeout_s=10,
            poll_s=1,
            on_tick=lambda e, l: ticks.append((e, l)),
            probe=lambda: next(seq),
            sleep=lambda s: now.__setitem__(0, now[0] + s),
            clock=lambda: now[0],
        )
        self.assertTrue(ok)
        self.assertEqual(final, [])
        self.assertEqual(ticks, [(0, 10), (1, 10), (2, 10)])

    def test_wait_for_network_change_until_connected_after_disconnect(self):
        disconnected: list[nc.NetInterface] = []
        reconnected = [nc.NetInterface("wlan0", "192.168.7.50", 24, False)]
        seq = iter([disconnected, reconnected])
        now = [0.0]
        ok, final = nc.wait_for_network_change(
            nc.network_signature(disconnected),
            until_connected=True,
            timeout_s=10,
            poll_s=1,
            probe=lambda: next(seq),
            sleep=lambda s: now.__setitem__(0, now[0] + s),
            clock=lambda: now[0],
        )
        self.assertTrue(ok)
        self.assertEqual(final, reconnected)

    def test_wait_for_network_change_times_out_when_unchanged(self):
        conflict = [nc.NetInterface("wlan0", "192.168.7.50", 24, False)]
        now = [0.0]
        ok, _ = nc.wait_for_network_change(
            nc.network_signature(conflict),
            until_clear=nc.HUB_USB_SUBNET,
            timeout_s=2,
            poll_s=1,
            probe=lambda: conflict,
            sleep=lambda s: now.__setitem__(0, now[0] + s),
            clock=lambda: now[0],
        )
        self.assertFalse(ok)


if __name__ == "__main__":
    unittest.main()
