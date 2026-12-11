#!/usr/bin/env python3
"""Build the ESP32's map pack: WORLD.MAP (the picker's background) and
country maps named "Region: Country" (mkcountry.py), into one folder.

    ./mkpack.py -o ../../dist/pack            # the default set
    ./mkpack.py -o ../../dist/pack --all      # every country (~35 MB)

The default set is ~2 MB: a 16 MB module (env esp32dev16, ~11.9 MB of
maps) takes it; a 4 MB board holds ~1.5 MB (fewer countries).
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

import countries
import mapv2
import mkcountry
import mkworld
from mkeurope import max_edges

DEFAULT = ("SE", "NO", "DK", "FI", "IS", "GB", "IE", "DE", "FR", "ES", "IT", "PL",
           "US", "CA", "BR", "ZA", "JP", "AU")


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("-o", "--out", type=Path, required=True)
    ap.add_argument("--all", action="store_true", help="every country")
    ap.add_argument("iso", nargs="*", help="these countries instead of the default set")
    a = ap.parse_args(argv)
    a.out.mkdir(parents=True, exist_ok=True)
    (a.out / "WORLD.MAP").write_bytes(mapv2.write(mkworld.build()))
    cs = {c.iso2: c for c in countries.countries()}
    want = sorted(cs) if a.all else [i.upper() for i in (a.iso or DEFAULT)]
    total, skipped = (a.out / "WORLD.MAP").stat().st_size, []
    for iso in want:
        c = cs.get(iso)
        if not c:
            skipped.append(f"{iso} (unknown)")
            continue
        try:
            m = mkcountry.build(c)
            if max_edges(m) > 512:
                skipped.append(f"{iso} (a tile over 512 edges)")
                continue
            raw = mapv2.write(m)
        except ValueError as e:   # does not fit int16 even in the coarsest unit
            skipped.append(f"{iso} ({e})")
            continue
        (a.out / f"{iso}.MAP").write_bytes(raw)
        total += len(raw)
        print(f"  {iso}.MAP {len(raw) // 1024:5d} KB  {m.name}", file=sys.stderr)
    print(f"wrote {a.out}: {len(want) - len(skipped) + 1} maps, {total // 1024} KB"
          + (f"; skipped {', '.join(skipped)}" if skipped else ""), file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
