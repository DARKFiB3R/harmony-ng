#!/usr/bin/env python3
"""Stage themes and fallback stock icons from extracted Harmony-NG 4.x bundles."""

import argparse
import json
import shutil
import tarfile
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("hub_bundle", type=Path)
    parser.add_argument("remote_bundle", type=Path)
    args = parser.parse_args()

    here = Path(__file__).resolve().parent
    destination = here.parents[1] / "android-app" / "public" / "assets"
    themes = args.remote_bundle / "bin" / "themes"
    for path in [themes / "colourful" / "theme.json", args.hub_bundle / "icons.tar.gz"]:
        if not path.is_file():
            parser.error(f"Missing release asset: {path}")

    (destination / "themes").mkdir(parents=True, exist_ok=True)
    entries = [{"id": "classic", "name": "Classic"}]
    for theme in sorted(themes.iterdir()):
        manifest = theme / "theme.json"
        if not manifest.is_file():
            continue
        entries.append({"id": theme.name, "name": json.loads(manifest.read_text(encoding="utf-8"))["name"]})
        with tarfile.open(destination / "themes" / f"{theme.name}.tar", "w", format=tarfile.USTAR_FORMAT) as archive:
            for path in sorted(theme.rglob("*")):
                if path.is_file():
                    archive.add(path, arcname=path.relative_to(theme).as_posix())
    (destination / "themes" / "index.json").write_text(json.dumps(entries), encoding="utf-8")
    shutil.copyfile(args.hub_bundle / "icons.tar.gz", destination / "theme-editor-stock.tar.gz")
    print(f"Staged themes and fallback stock icons in {destination}")


if __name__ == "__main__":
    main()
