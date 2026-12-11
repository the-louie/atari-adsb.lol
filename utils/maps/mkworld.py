#!/usr/bin/env python3
"""Build WORLD.MAP (.MAP v2): the map picker's background. Land and the
largest lakes at the overview level only, in 1 km units around 0 N 0 E
(the whole world fits int16), and the picker's regions as labelled
points (type 3, REGION).

    ./mkworld.py -o ../../dist/pack/WORLD.MAP
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

import countries
import mapv2
import mksweden as base

# Where each region's label goes: lat, lon (countries.REGIONS)
LABELS = {
    "Africa": (5.0, 20.0), "Asia": (47.0, 90.0), "Europe": (52.0, 15.0),
    "North America": (45.0, -100.0), "Oceania": (-25.0, 135.0), "South America": (-15.0, -60.0),
}
TOL = 60          # map units (km): the picker shows the world at ~80 km a pixel
MIN_AREA = 20000  # square units: islands and lakes smaller than ~140 km across go


def build() -> mapv2.MapV2:
    base.LAT0, base.LON0, base.UNIT_M = 0.0, 0.0, 1000
    base.M_LON = 111320.0
    base.REGION = (-180.0, -85.0, 180.0, 85.0)
    w, h, _ = base.SCREENS[0]
    base.RANGE_KM = 20037.0 * h / w             # the whole width on the overview
    bx = base.box()
    m = mapv2.MapV2(0, 0, base.UNIT_M, round(base.RANGE_KM * 1000 / base.UNIT_M), name="World")
    land = base._rings("land", TOL, MIN_AREA, bx)
    lakes = base._rings("lakes", TOL, MIN_AREA, bx)
    m.sections.append(mapv2.Section(mapv2.LAND, mapv2.OVERVIEW, base.polygons(land, base.OVER_TILE, bx)))
    m.sections.append(mapv2.Section(mapv2.LAKE, mapv2.OVERVIEW, base.polygons(lakes, base.OVER_TILE, bx)))
    m.sections.append(mapv2.Section(mapv2.COAST, mapv2.OVERVIEW, base.coastlines(land + lakes, bx)))
    pts = []
    for region in countries.REGIONS:
        lat, lon = LABELS[region]
        x, y = base.project(lon, lat)
        pts.append((mapv2.REGION, round(x), round(y), region))
    m.sections.append(mapv2.Section(mapv2.POINTS, mapv2.EVERY, pts))
    base.add_pictures(m)
    m.sections.sort(key=lambda s: {mapv2.POINTS: 0, mapv2.PICTURE: 1}.get(s.kind, 2))
    return m


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("-o", "--out", type=Path, required=True)
    a = ap.parse_args(argv)
    raw = mapv2.write(build())
    a.out.parent.mkdir(parents=True, exist_ok=True)
    a.out.write_bytes(raw)
    print(f"wrote {a.out}: {len(raw)} bytes", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
