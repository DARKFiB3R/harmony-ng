#!/usr/bin/env python3
"""Write the name lookup of payload/source/remote_stock_icons.c from its list of icon paths.

Each icon of s_stock_icon_paths is found by its file name in lower case, with and without ".png";
ALIASES adds names of our own and decides where a short name means another icon. Run this after a
change of the list: every offset after a new name moves.

    python3 tools/gen_stock_icon_lookup.py           # rewrite the two tables
    python3 tools/gen_stock_icon_lookup.py --check   # exit 1 when they are not up to date
"""
import pathlib
import re
import sys

SOURCE = pathlib.Path(__file__).resolve().parent.parent / "payload" / "source" / "remote_stock_icons.c"

# name: icon id, for the name and the name with ".png"
ALIASES = {
    "apple": 24, "game": 567, "generic": 569, "light": 464, "movie": 442, "music": 270, "pc": 182, "power": 38,
    "poweroff": 38, "receiver": 669, "roku": 260, "smarttv": 890, "watchtv": 890,
}
# only the name itself: "switch.png" is the stock icon of that name
ALIASES_EXACT = {"switch": 366}


def rows(items: list[str], per_row: int, sep: str) -> str:
    return (sep.rstrip() + "\n").join("    " + sep.join(items[i:i + per_row]) for i in range(0, len(items), per_row))


def generate(text: str) -> str:
    """text with both tables written anew"""
    listed = re.search(r"s_stock_icon_paths\[\d+\] = \{\n(.*?)\n\};", text, re.S)
    if not listed:
        sys.exit(f"[-] s_stock_icon_paths not found in {SOURCE}")
    ids = {}
    for icon, path in enumerate(re.findall(r'^\s+"([^"]+)",', listed.group(1), re.M), 1):
        name = path.rsplit("/", 1)[1].lower()
        for key in (name, name.removesuffix(".png")):
            if key in ids:
                sys.exit(f"[-] {key}: icons {ids[key]} and {icon} have the same name")
            ids[key] = icon
    for name, icon in ALIASES.items():
        ids[name] = ids[name + ".png"] = icon
    ids.update(ALIASES_EXACT)

    keys, entries, offset = sorted(ids), [], 0
    for key in keys:
        entries.append(f"{{{offset}, {ids[key]}}}")
        offset += len(key) + 1
    if offset > 0x10000:
        sys.exit("[-] the names no longer fit icon_lookup_t.key_off (uint16_t)")
    tables = ("static const char s_icon_lookup_keys[] =\n" + rows([f'"{k}\\0"' for k in keys], 4, " ") + ";\n\n"
              "static const icon_lookup_t s_icon_lookup[] = {\n" + rows(entries, 6, ", ") + ",\n};\n")
    new, count = re.subn(r"static const char s_icon_lookup_keys\[\] =\n.*?\n\};\n", lambda _: tables, text, flags=re.S)
    if count != 1:
        sys.exit(f"[-] s_icon_lookup_keys not found in {SOURCE}")
    return new


def main() -> None:
    old = SOURCE.read_text(encoding="utf-8")
    new = generate(old)
    if sys.argv[1:] == ["--check"]:
        if new != old:
            sys.exit(f"[-] {SOURCE.name} is not up to date: run tools/gen_stock_icon_lookup.py")
    elif sys.argv[1:]:
        sys.exit(__doc__)
    elif new != old:
        SOURCE.write_text(new, encoding="utf-8")


if __name__ == "__main__":
    main()
