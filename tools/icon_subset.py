#!/usr/bin/env python3
"""Host-side subset extraction of Logitech Hub icons (mirrors payload/source/icon_trim.c).

Computes the exact icon stems referenced by a Hub's configuration (including the alias table and
Home Assistant standard icons), extracts only the matching PNG files from an icons.tar.gz archive,
and packs them with names.txt into a small tar.gz ready to unpack into /data/harmony/stock_icons/.
"""

from __future__ import annotations

import io
import json
import pathlib
import re
import tarfile
from collections.abc import Iterable

# Exact mirror of payload/source/icon_trim.c icon_trim_stem()
_VARIANT_SUFFIXES = ("_smallon", "_small", "_on", "_off")

# Exact mirror of payload/source/icon_trim.c icon_trim_alias()
ICON_ALIASES: dict[str, str] = {
    "watchtv.png": "tv.png",
    "smarttv.png": "tv.png",
    "movie.png": "BAB09C4A-E61D-4284-B1F3-84135F562217_small.png",
    "music.png": "72D0AAB4-2ED8-4644-84D2-0031BDAE356E_small.png",
    "apple.png": "0F40F257-68C8-4F24-9561-3CB3441DA395_small.png",
    "roku.png": "6EBD03B8-C815-48BE-ADBB-D36E06CAAC5E_small.png",
    "pc.png": "computer.png",
    "receiver.png": "heos.png",
    "light.png": "bulb.png",
    "poweroff.png": "power_off.png",
    "generic.png": "default.png",
}

# Exact mirror of payload/source/icon_trim.c icon_refs_add_standard()
STANDARD_ICONS: tuple[str, ...] = (
    "home.png",
    "bulb_on.png",
    "plug_on.png",
    "power_on.png",
    "blinds_on.png",
    "9CCF9A96-B984-4AEB-9227-9B565FF74E06_on.png",
    "72D0AAB4-2ED8-4644-84D2-0031BDAE356E_small.png",
)

# Uploaded/dynamic icon prefixes ignored when counting stock icon references
_DYNAMIC_PREFIXES = ("device_", "activity_", "custom_")

_PNG_REF_RE = re.compile(r'([^"/\\]+\.png)(?:["?#]|$)', re.IGNORECASE)


def icon_stem(name: str | None) -> str:
    """Return the normalized lowercase stem matching icon_trim_stem() in icon_trim.c."""
    if not name:
        return ""
    base = name.rsplit("/", 1)[-1]
    base = re.split(r"[?#]", base, maxsplit=1)[0]
    dot = base.rfind(".")
    if dot != -1:
        base = base[:dot]
    lower = base.lower()
    for suffix in _VARIANT_SUFFIXES:
        if len(lower) > len(suffix) and lower.endswith(suffix):
            base = base[: -len(suffix)]
            break
    return base.lower()


def _add_ref(stems: set[str], name: str) -> None:
    stem = icon_stem(name)
    if stem:
        stems.add(stem)
    base = name.rsplit("/", 1)[-1]
    file_name = re.split(r"[?#]", base, maxsplit=1)[0]
    alias = ICON_ALIASES.get(file_name)
    if alias:
        alias_stem = icon_stem(alias)
        if alias_stem:
            stems.add(alias_stem)


def _walk_json(stems: set[str], node: object) -> None:
    if isinstance(node, dict):
        for key, value in node.items():
            if isinstance(key, str) and key.split("?", 1)[0].split("#", 1)[0].lower().endswith(".png"):
                _add_ref(stems, key)
            _walk_json(stems, value)
    elif isinstance(node, list):
        for item in node:
            _walk_json(stems, item)
    elif isinstance(node, str) and node.split("?", 1)[0].split("#", 1)[0].lower().endswith(".png"):
        _add_ref(stems, node)


def collect_stems_from_names(names: Iterable[str], *, include_standard: bool = True) -> list[str]:
    """Build sorted unique icon stems from extracted PNG filenames/URLs."""
    stems: set[str] = set()
    for raw in names:
        cleaned = raw.strip().rstrip('"?#')
        if cleaned:
            _add_ref(stems, cleaned)
    if include_standard:
        for std in STANDARD_ICONS:
            _add_ref(stems, std)
    return sorted(stems)


def collect_stems_from_json(json_texts: Iterable[str], *, include_standard: bool = True) -> list[str]:
    """Build sorted unique icon stems from raw Hub JSON config file contents."""
    stems: set[str] = set()
    for text in json_texts:
        try:
            node = json.loads(text)
        except ValueError:
            for m in _PNG_REF_RE.finditer(text):
                _add_ref(stems, m.group(1))
        else:
            _walk_json(stems, node)
    if include_standard:
        for std in STANDARD_ICONS:
            _add_ref(stems, std)
    return sorted(stems)


def count_stock_stems(stems: Iterable[str]) -> int:
    """Count non-dynamic stems for user-facing messaging."""
    return sum(1 for s in stems if s and not s.startswith(_DYNAMIC_PREFIXES))


def extract_needed_icons(archive: pathlib.Path, stems: Iterable[str]) -> tuple[dict[str, bytes], str]:
    """Extract only PNG members matching stems from icons.tar.gz without modifying the archive.

    Returns (filename_to_bytes, names_txt_content).
    """
    wanted = {s.lower() for s in stems if s}
    files: dict[str, bytes] = {}
    with tarfile.open(archive, "r:*") as tar:
        for member in tar.getmembers():
            if not member.isfile():
                continue
            name = member.name.rsplit("/", 1)[-1]
            if not name or name.startswith(".") or not name.lower().endswith(".png"):
                continue
            if icon_stem(name) not in wanted:
                continue
            extracted = tar.extractfile(member)
            if extracted is None:
                continue
            data = extracted.read()
            if data:
                files[name] = data
    names_txt = "".join(f"{s}\n" for s in sorted(wanted))
    return files, names_txt


def build_subset_tar_gz(files: dict[str, bytes], names_txt: str) -> bytes:
    """Pack extracted PNGs and names.txt into an in-memory tar.gz for /data/harmony/stock_icons/."""
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w:gz") as tar:
        for name in sorted(files):
            data = files[name]
            info = tarfile.TarInfo(name=name)
            info.size = len(data)
            info.mode = 0o644
            tar.addfile(info, io.BytesIO(data))
        names_bytes = names_txt.encode("utf-8")
        info = tarfile.TarInfo(name="names.txt")
        info.size = len(names_bytes)
        info.mode = 0o644
        tar.addfile(info, io.BytesIO(names_bytes))
    return buf.getvalue()
