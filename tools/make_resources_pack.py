#!/usr/bin/env python3
"""Builds drawgui-resources-<version>.zip: all four themes + the full Fluent UI
System Icons (regular + filled, 20px) + LICENSE + an icon name index.

  make_resources_pack.py --root <repo> --fluent <fluentui-system-icons checkout> \
      --version 0.3.0-preview.9 -o drawgui-resources-0.3.0-preview.9.zip
"""
import argparse
import json
import re
import zipfile
from pathlib import Path

FLUENT_TAG = "1.1.347"


def short_name(folder: str) -> str:
    return re.sub(r"[^a-z0-9]+", "-", folder.lower()).strip("-")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", required=True)
    ap.add_argument("--fluent", required=True)
    ap.add_argument("--version", required=True)
    ap.add_argument("-o", required=True)
    a = ap.parse_args()
    root, fl = Path(a.root), Path(a.fluent)
    entries = {}
    manifest = {"name": "drawgui-resources", "version": a.version, "drawgui": a.version,
                "fluentui-system-icons": FLUENT_TAG}
    entries["manifest.json"] = (json.dumps(manifest, indent=1) + "\n").encode()
    entries["themes/fluent2/theme.json"] = (root / "themes/builtin/theme.json").read_bytes()
    for t in sorted((root / "themes/presets").iterdir()):
        if (t / "theme.json").is_file():
            entries[f"themes/{t.name}/theme.json"] = (t / "theme.json").read_bytes()
    names = set()
    for d in sorted((fl / "assets").iterdir()):
        svg = d / "SVG"
        if not svg.is_dir():
            continue
        n = short_name(d.name)
        for style in ("regular", "filled"):
            f = svg / f"ic_fluent_{re.sub(r'[^a-z0-9]+', '_', d.name.lower()).strip('_')}_20_{style}.svg"
            if f.is_file():
                entries[f"icons/fluent/{style}/{n}.svg"] = f.read_bytes()
                names.add(n)
    entries["icons/fluent/LICENSE"] = (fl / "LICENSE").read_bytes()
    entries["icons/fluent/index.txt"] = ("\n".join(sorted(names)) + "\n").encode()
    entries["LICENSE"] = (root / "LICENSE").read_bytes()
    with zipfile.ZipFile(a.o, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name in sorted(entries):
            info = zipfile.ZipInfo(name, (2020, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            z.writestr(info, entries[name])
    print(f"{a.o}: {len(entries)} files, {len(names)} icons")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
