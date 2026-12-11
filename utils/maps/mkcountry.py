#!/usr/bin/env python3
"""Build a country's .MAP (v2): the country and its surroundings, filled
land and lakes, borders, its largest cities and its airports with
scheduled service; named "Region: Country" for the ESP32's map picker.
The same maker as mksweden.py, around the country's centre, in the
smallest unit (100 m and up) that keeps the map inside int16.

    ./mkcountry.py NO -o NORWAY.MAP
    ./mkcountry.py --list            # the ISO codes

Data: Natural Earth 10m and OurAirports (public domain), cached in .necache/.
"""
from __future__ import annotations

import argparse
import csv
import io
import math
import sys
from pathlib import Path

import countries
import mapv2
import mkairports
import mksweden as base
from mkeurope import max_edges

UNITS = (100, 200, 400, 1000, 2000)   # metres per map unit, finest first
MARGIN = 0.15                         # surroundings: this much of the extent on each side
MIN_MARGIN_DEG = 1.0
LIMIT = 30000                         # map units from the centre: int16 with room


def frame(c: countries.Country):
    """(lat0, lon0, region box, unit, range km) for the country"""
    lo0, la0, lo1, la1 = c.bounds
    mx = max((lo1 - lo0) * MARGIN, MIN_MARGIN_DEG)
    my = max((la1 - la0) * MARGIN, MIN_MARGIN_DEG)
    box = (lo0 - mx, max(la0 - my, -85.0), lo1 + mx, min(la1 + my, 85.0))
    lat0, lon0 = (box[1] + box[3]) / 2, (box[0] + box[2]) / 2
    half_h = (box[3] - box[1]) / 2 * base.M_LAT / 1000
    half_w = (box[2] - box[0]) / 2 * 111.320 * math.cos(math.radians(lat0))
    unit = next((u for u in UNITS if max(half_h, half_w) * 1000 / u <= LIMIT), UNITS[-1])
    w, h, _ = base.SCREENS[0]
    range_km = max((la1 - la0) / 2 * base.M_LAT / 1000 * 1.1, half_w * h / w)   # the country fills the overview
    range_km = min(range_km, LIMIT * unit / 1000)
    return lat0, lon0, box, unit, range_km


def airports_of(iso2: str):
    def load():
        mkairports.load()   # fetches the cache
        rows = csv.DictReader(io.StringIO(mkairports.CACHE.read_text(encoding="utf-8")))
        out = [r for r in rows if r["iso_country"] == iso2 and r["iata_code"]
               and r["type"] in ("large_airport", "medium_airport") and r["scheduled_service"] == "yes"]
        return sorted(out, key=lambda r: r["iata_code"])
    return load


def configure(c: countries.Country) -> str:
    lat0, lon0, box, unit, range_km = frame(c)
    base.LAT0, base.LON0, base.REGION, base.UNIT_M, base.RANGE_KM = lat0, lon0, box, unit, range_km
    base.M_LON = 111320.0 * math.cos(math.radians(lat0))
    base.CITIES = countries.cities(c.iso2)
    base.airports = airports_of(c.iso2)
    return f"{c.region}: {c.name}"[:40]


def build(c: countries.Country) -> mapv2.MapV2:
    name = configure(c)
    m = base.build(name)
    base.add_pictures(m)
    m.sections.sort(key=lambda s: {mapv2.POINTS: 0, mapv2.PICTURE: 1}.get(s.kind, 2))
    return m


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("iso", nargs="?", help="ISO 3166 two-letter code, e.g. NO")
    ap.add_argument("-o", "--out", type=Path)
    ap.add_argument("--list", action="store_true")
    a = ap.parse_args(argv)
    cs = {c.iso2: c for c in countries.countries()}
    if a.list or not a.iso:
        for c in cs.values():
            print(f"{c.iso2}  {c.region:14} {c.name}")
        return 0
    c = cs.get(a.iso.upper())
    if not c:
        print(f"no country {a.iso}; --list shows the codes", file=sys.stderr)
        return 1
    m = build(c)
    edges = max_edges(m)
    if edges > 512:
        print(f"{c.iso2}: a polygon tile has {edges} edges; the Atari fills 512", file=sys.stderr)
        return 1
    raw = mapv2.write(m)
    out = a.out or Path(f"{c.iso2}.MAP")
    out.write_bytes(raw)
    print(f"wrote {out}: {len(raw)} bytes, {m.name!r}, {base.UNIT_M} m units, "
          f"range {base.RANGE_KM:.0f} km", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
