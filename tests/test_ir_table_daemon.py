#!/usr/bin/env python3
"""
An infrared code of a protocol that is only in the protocol table goes out through hub_daemon
(POST /api/ir-send, --dry-run). The Hub's own program has no table of its own: it maps
/data/harmony/ir_protocols.bin, which build/compile_all.sh builds beside it. tests/mips.sh runs
this test on that program; a host build has the table compiled in.
"""

import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hub_harness import BIN_DIR, REPO_ROOT, HubHarness  # noqa: E402

PORT = 9141
CODES = ("G:Samsung 32 Bit:()(0xE0E040BF)():1", "G:Logitech 24 Bit:()(0x123456)():3")
failed = 0


def check(cond, name, detail=""):
    global failed
    print("  %s %s%s" % ("PASS" if cond else "FAIL", name, "" if cond else ": " + str(detail)))
    failed += 0 if cond else 1


def send(hub):
    return [hub.http_post("/api/ir-send", {"deviceId": "ir_table_tv", "command": "C%d" % i}) for i in range(len(CODES))]


def main():
    with HubHarness(port=PORT) as hub:
        st, r = hub.http_post("/api/device-save", {
            "id": "ir_table_tv", "name": "TV", "type": "TV", "transport": "ir",
            "commands": [{"name": "C%d" % i, "keyCode": code} for i, code in enumerate(CODES)]})
        check(st == 200, "a device is saved", (st, r))
        if BIN_DIR:
            check(all(st != 200 for st, _ in send(hub)), "without the file the codes are refused", send(hub))
            table = os.path.join(REPO_ROOT, "payload", "bin", "ir_protocols.bin")
            hub.restart(while_down=lambda: shutil.copy(table, hub.data_dir))
        for code, (st, r) in zip(CODES, send(hub)):
            check(st == 200, "%s is sent" % code, (st, r))
    if failed:
        sys.exit("%d infrared table checks failed" % failed)
    print("all infrared table checks passed")


if __name__ == "__main__":
    main()
