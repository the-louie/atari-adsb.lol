#!/usr/bin/env python3
"""Build EUROPE.MAP (.MAP v2): Europe from 12 W to 32 E and 35 N to 71 N,
at SWEDEN.MAP's detail, with the large airports and the capitals. The
same maker as mksweden.py, around another centre.

    ./mkeurope.py -o ../../dist/EUROPE.MAP

Data: Natural Earth 10m and OurAirports (public domain), cached in .necache/.
"""
from __future__ import annotations

import argparse
import csv
import io
import math
import sys
from pathlib import Path

import mapv2
import mkairports
import mksweden as base

# 53 N 10 E: the region's corners stay within +-3200 km (int16 at 100 m):
# 22 degrees of longitude either side at cos(53) is ~1470 km, 18 of
# latitude ~2000 km
LAT0, LON0 = 53.0, 10.0
RANGE_KM = 2000                       # the whole region, top to bottom
REGION = (-12.0, 35.0, 32.0, 71.0)

CITIES = [
    ("London", 51.51, -0.13), ("Paris", 48.86, 2.35), ("Berlin", 52.52, 13.40),
    ("Madrid", 40.42, -3.70), ("Roma", 41.90, 12.50), ("Wien", 48.21, 16.37),
    ("Warszawa", 52.23, 21.01), ("Stockholm", 59.33, 18.07), ("Oslo", 59.91, 10.75),
    ("København", 55.68, 12.57), ("Helsinki", 60.17, 24.94), ("Dublin", 53.35, -6.26),
    ("Lisboa", 38.72, -9.14), ("Amsterdam", 52.37, 4.90), ("Bruxelles", 50.85, 4.35),
    ("Praha", 50.08, 14.44), ("Budapest", 47.50, 19.04), ("Bern", 46.95, 7.45),
    ("Athina", 37.98, 23.73), ("Bucuresti", 44.43, 26.10), ("Kyiv", 50.45, 30.52),
    ("Tallinn", 59.44, 24.75), ("Riga", 56.95, 24.11), ("Vilnius", 54.69, 25.28),
    ("Reykjavík", 64.15, -21.94),
]


def airports() -> list[dict]:
    """Large airports with scheduled service and an IATA code in the region"""
    mkairports.load()   # fetches the cache
    rows = csv.DictReader(io.StringIO(mkairports.CACHE.read_text(encoding="utf-8")))
    out = [r for r in rows
           if r["iata_code"] and r["type"] == "large_airport" and r["scheduled_service"] == "yes"
           and REGION[0] <= float(r["longitude_deg"]) <= REGION[2]
           and REGION[1] <= float(r["latitude_deg"]) <= REGION[3]]
    return sorted(out, key=lambda r: r["iata_code"])


def configure() -> None:
    base.LAT0, base.LON0, base.RANGE_KM, base.REGION = LAT0, LON0, RANGE_KM, REGION
    base.M_LON = 111320.0 * math.cos(math.radians(LAT0))
    base.CITIES = CITIES
    base.airports = airports


def max_edges(m: mapv2.MapV2) -> int:
    """The most edges in one polygon tile: atari-prg/src/mapview.c fills up
    to FILL_EDGES (512)"""
    return max((sum(len(r) - 1 for r in poly) for s in m.sections if s.kind in (mapv2.LAND, mapv2.LAKE)
                for poly in s.items), default=0)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("-o", "--out", type=Path, required=True)
    a = ap.parse_args(argv)
    configure()
    m = base.build("Europe")
    edges = max_edges(m)
    if edges > 512:
        print(f"a polygon tile has {edges} edges; the Atari fills 512", file=sys.stderr)
        return 1
    base.add_pictures(m)
    m.sections.sort(key=lambda s: {mapv2.POINTS: 0, mapv2.PICTURE: 1}.get(s.kind, 2))
    raw = mapv2.write(m)
    a.out.write_bytes(raw)
    print(f"wrote {a.out}: {len(raw)} bytes, {edges} edges in the largest tile", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
