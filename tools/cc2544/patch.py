#!/usr/bin/env python3
"""Adds the fast receive loop (fast_v72.asm) to a CC2544 v72 firmware read from the remote itself.

    patch.py STOCK.bin PATCHED.bin

The stock firmware is Logitech's and is not in this repository: STOCK.bin is what
remote_cc2544.py read from the remote (32 KB), PATCHED.bin the 28 KB the programmer takes.
"""
import hashlib
import pathlib
import sys

from asm8051 import assemble

ORG = 0x4000
FIRMWARE = 28 * 1024
# address: (stock bytes, label called instead, or jumped to if it was no call)
HOOKS = {0x2800: ("1231ab", "fast"), 0x2811: ("1231ab", "fast"), 0x0F52: ("121955", "reread"),
         0x277C: ("120888", "init"), 0x2986: ("122718", "begin"), 0x006B: ("02297a", "isr"),
         0x27FD: ("122acb", "poke")}
# the firmware up to 0x3B76 without its three version bytes
VERSION_BYTES = (0x083D, 0x1646, 0x22B2)
END = 0x3B76
SHA256 = "cf96e73ca7b3d21482f7bf04b930f79817b664580e9023fbe381e2f141e813ea"


def stock_ok(image):
    head = bytearray(image[:END])
    for a in VERSION_BYTES:
        head[a] = 0
    return hashlib.sha256(head).hexdigest() == SHA256 and set(image[END:FIRMWARE]) == {0xFF}


def patched(image):
    if not stock_ok(image):
        raise SystemExit("not the stock CC2544 firmware v72 of a screen remote")
    out = bytearray(image[:FIRMWARE])
    code, labels = assemble(pathlib.Path(__file__).with_name("fast_v72.asm").read_text(), ORG)
    out[ORG:ORG + len(code)] = code
    for addr, (old, label) in HOOKS.items():
        assert out[addr:addr + 3] == bytes.fromhex(old)
        out[addr:addr + 3] = (b"\x02" if old[:2] != "12" else b"\x12") + labels[label].to_bytes(2, "big")
    return bytes(out)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    pathlib.Path(sys.argv[2]).write_bytes(patched(pathlib.Path(sys.argv[1]).read_bytes()))
