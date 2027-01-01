#!/usr/bin/env python3
"""The remote's copy of the radio's added code is the one tools/cc2544/fast_v72.asm gives."""
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools/cc2544"))
import patch  # noqa: E402

if (ROOT / "payload/source/remote/cc2544_fast_v72.h").read_text() != patch.header():
    sys.exit("cc2544_fast_v72.h is old: run tools/cc2544/patch.py --header (see its text)")
print("[+] cc2544_fast_v72.h is the code of fast_v72.asm")
