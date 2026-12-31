#!/usr/bin/env python3
"""Tests for tools/icon_subset.py (host-side mirror of payload/source/icon_trim.c)."""

from __future__ import annotations

import io
import pathlib
import sys
import tarfile
import tempfile
import unittest

REPO = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))

import icon_subset  # noqa: E402


class IconSubsetTests(unittest.TestCase):
    def test_icon_stem_matches_c_tests(self):
        cases = [
            ("tv.png", "tv"),
            ("BAB09C4A-E61D-4284-B1F3-84135F562217_small.png", "bab09c4a-e61d-4284-b1f3-84135f562217"),
            ("bulb_on.png", "bulb"),
            ("bulb_off.png", "bulb"),
            ("x_smallon.png", "x"),
            ("/assets/icons/Power_Off.png?v=3", "power"),
            ("_small.png", "_small"),
            ("", ""),
            (None, ""),
        ]
        for raw, want in cases:
            with self.subTest(raw=raw):
                self.assertEqual(icon_subset.icon_stem(raw), want)

    def test_collect_stems_from_names_aliases_and_standard(self):
        stems = icon_subset.collect_stems_from_names([
            'movie.png"',
            '/assets/icons/heos_small.png?v=2',
            'device_3.png"',
            'watchtv.png#x',
        ])
        self.assertIn("movie", stems)
        self.assertIn("bab09c4a-e61d-4284-b1f3-84135f562217", stems)
        self.assertIn("heos", stems)
        self.assertIn("watchtv", stems)
        self.assertIn("tv", stems)
        self.assertIn("home", stems)
        self.assertIn("bulb", stems)
        self.assertIn("device_3", stems)
        # Dynamic prefixes are excluded from user-facing count
        self.assertNotEqual(icon_subset.count_stock_stems(stems), len(stems))

    def test_collect_stems_from_json_keys_and_values(self):
        stems = icon_subset.collect_stems_from_json([
            '{"devices":[{"icon":"heos.png","name":"heos"}],"tv.png":1,"label":"not an image"}',
            '{not valid json "roku.png"',
        ], include_standard=False)
        self.assertIn("heos", stems)
        self.assertIn("tv", stems)
        self.assertIn("roku", stems)
        self.assertIn("6ebd03b8-c815-48be-adbb-d36e06caac5e", stems)
        self.assertNotIn("not an image", stems)

    def test_extract_and_pack_subset_only(self):
        with tempfile.TemporaryDirectory() as td:
            archive = pathlib.Path(td) / "icons.tar.gz"
            with tarfile.open(archive, "w:gz") as tar:
                for name, data in (
                    ("icons/tv.png", b"TV"),
                    ("icons/tv_small.png", b"TVS"),
                    ("icons/unused.png", b"NO"),
                    ("icons/home.png", b"HOME"),
                    ("icons/BAB09C4A-E61D-4284-B1F3-84135F562217_small.png", b"MOV"),
                ):
                    info = tarfile.TarInfo(name)
                    info.size = len(data)
                    tar.addfile(info, io.BytesIO(data))

            stems = icon_subset.collect_stems_from_names(["watchtv.png", "movie.png"])
            files, names_txt = icon_subset.extract_needed_icons(archive, stems)
            self.assertEqual(
                sorted(files),
                ["BAB09C4A-E61D-4284-B1F3-84135F562217_small.png", "home.png", "tv.png", "tv_small.png"],
            )
            self.assertNotIn("unused.png", files)
            self.assertIn("tv\n", names_txt)
            self.assertIn("movie\n", names_txt)

            packed = icon_subset.build_subset_tar_gz(files, names_txt)
            with tarfile.open(fileobj=io.BytesIO(packed), mode="r:gz") as out:
                names = sorted(out.getnames())
                self.assertEqual(
                    names,
                    ["BAB09C4A-E61D-4284-B1F3-84135F562217_small.png", "home.png", "names.txt", "tv.png", "tv_small.png"],
                )
                self.assertEqual(out.extractfile("tv.png").read(), b"TV")


if __name__ == "__main__":
    unittest.main()
