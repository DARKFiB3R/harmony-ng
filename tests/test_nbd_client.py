#!/usr/bin/env python3
"""build/kernel6/nbd_client.c: the handshake with an NBD server (fixed newstyle, NBD_OPT_GO). The
kernel's side (netlink) needs a kernel with nbd and root: not tested here."""

from __future__ import annotations

import pathlib
import shutil
import socket
import struct
import subprocess
import tempfile
import threading
import unittest

REPO_DIR = pathlib.Path(__file__).resolve().parent.parent
SOURCE = REPO_DIR / "build" / "kernel6" / "nbd_client.c"
CC = shutil.which("gcc") or shutil.which("cc")
REPLY = struct.Struct(">QIII")
MAGIC = 0x3E889045565A9


def server(sock: socket.socket, hello: bytes, replies: list[tuple[int, bytes]], seen: dict) -> None:
    conn, _ = sock.accept()
    with conn, conn.makefile("rb") as f:
        conn.sendall(hello)
        head = f.read(20)
        if len(head) < 20:
            return
        seen["flags"], seen["magic"], seen["opt"], size = struct.unpack(">I8sII", head)
        seen["data"] = f.read(size)
        conn.sendall(b"".join(REPLY.pack(MAGIC, 7, kind, len(data)) + data for kind, data in replies))
        f.read(1)


@unittest.skipUnless(CC, "no C compiler")
class NbdClient(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.tmp.cleanup)
        cls.bin = pathlib.Path(cls.tmp.name) / "nbd_client"
        subprocess.run([CC, "-Wall", "-Wextra", "-Werror", "-o", str(cls.bin), str(SOURCE)], check=True)

    def probe(self, replies, hello=b"NBDMAGICIHAVEOPT\0\3"):
        seen: dict = {}
        with socket.create_server(("127.0.0.1", 0)) as sock:
            t = threading.Thread(target=server, args=(sock, hello, replies, seen))
            t.start()
            p = subprocess.run([str(self.bin), "probe", "127.0.0.1", str(sock.getsockname()[1]), "hub"],
                               capture_output=True, text=True, timeout=30)
            t.join(10)
        return p, seen

    def test_size_flags_and_block_size(self):
        size = 5 << 30   # more than 32 bits
        p, seen = self.probe([(3, struct.pack(">HQH", 0, size, 1 | 4)),
                              (3, struct.pack(">HIII", 3, 4096, 4096, 1 << 20)), (1, b"")])
        self.assertEqual((p.returncode, p.stdout), (0, f"size={size} readonly=0 flush=1 block=4096\n"), p.stderr)
        self.assertEqual((seen["flags"], seen["magic"], seen["opt"]), (3, b"IHAVEOPT", 7))
        self.assertEqual(seen["data"], b"\0\0\0\3hub\0\1\0\3")

    def test_read_only(self):
        p, _ = self.probe([(3, struct.pack(">HQH", 0, 1 << 20, 1 | 2)), (1, b"")])
        self.assertEqual(p.stdout, "size=1048576 readonly=1 flush=0 block=512\n")

    def test_refused_export(self):
        p, _ = self.probe([(0x80000006, b"no such export")])
        self.assertEqual(p.returncode, 1)
        self.assertIn("refuses export 'hub' (error 6: no such export)", p.stderr)

    def test_no_size(self):
        p, _ = self.probe([(1, b"")])
        self.assertEqual(p.returncode, 1)
        self.assertIn("gave no size", p.stderr)

    def test_other_server(self):
        for hello in (b"SSH-2.0-dropbear\r\n", b"NBDMAGICIHAVEOPT\0\0"):
            p, _ = self.probe([], hello)
            self.assertEqual(p.returncode, 1)
            self.assertIn("not an NBD server", p.stderr)


if __name__ == "__main__":
    unittest.main()
