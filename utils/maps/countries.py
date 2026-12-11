"""Countries and cities from Natural Earth (public domain), for the
country maps (mkcountry.py) and the world map's regions.

    python3 countries.py        # every country: ISO code, region, name
"""
from __future__ import annotations

import struct
import sys
from dataclasses import dataclass, field

import mkmap

# The picker's regions: Natural Earth's continents, without Antarctica
# and the open ocean
REGIONS = ("Africa", "Asia", "Europe", "North America", "Oceania", "South America")


def read_dbf(data: bytes) -> list[dict[str, str]]:
    """dBase III records as {field: text}, stripped; deleted ones skipped"""
    n, hlen, rlen = struct.unpack_from("<IHH", data, 4)
    fields, off = [], 32
    while data[off] != 0x0D:
        name = data[off:off + 11].split(b"\0")[0].decode("ascii")
        fields.append((name, data[off + 16]))
        off += 32
    out = []
    for i in range(n):
        rec = data[hlen + i * rlen:hlen + (i + 1) * rlen]
        if rec[:1] == b"*":
            continue
        row, at = {}, 1
        for name, ln in fields:
            row[name] = rec[at:at + ln].decode("utf-8", "replace").strip(" \0")
            at += ln
        out.append(row)
    return out


@dataclass
class Country:
    iso2: str
    name: str
    region: str
    bounds: tuple[float, float, float, float]    # lon min, lat min, lon max, lat max
    rings: list = field(repr=False, default_factory=list)


def _iso2(row: dict) -> str:
    """Natural Earth leaves ISO_A2 at -99 for a few (France, Norway):
    ISO_A2_EH has them"""
    for k in ("ISO_A2", "ISO_A2_EH", "WB_A2"):
        v = row.get(k, "")
        if len(v) == 2 and v.isalpha():
            return v.upper()
    return ""


def countries() -> list[Country]:
    shapes = mkmap.read_shapefile_records(mkmap.fetch("countries"))
    rows = read_dbf(mkmap.fetch("countries", "dbf"))
    out = []
    for row, rings in zip(rows, shapes):
        iso = _iso2(row)
        region = row.get("CONTINENT", "")
        if not iso or region not in REGIONS:
            continue
        # Bounds of the main part: rings far from the largest one (French
        # Guiana, Svalbard ...) would stretch the map across an ocean
        big = max(rings, key=len)
        bx = (min(p[0] for p in big), min(p[1] for p in big), max(p[0] for p in big), max(p[1] for p in big))
        out.append(Country(iso, row.get("NAME", iso), region, bx, rings))
    # Territories can share a code with their country (Brazilian I. BR,
    # Coral Sea Is. AU): the record with the most points is the country
    best: dict[str, Country] = {}
    for c in out:
        if c.iso2 not in best or sum(map(len, c.rings)) > sum(map(len, best[c.iso2].rings)):
            best[c.iso2] = c
    return sorted(best.values(), key=lambda c: (c.region, c.name))


def cities(iso2: str, n: int = 12) -> list[tuple[str, float, float]]:
    """A country's capital first, then its largest places: (name, lat, lon)"""
    rows = read_dbf(mkmap.fetch("places", "dbf"))
    mine = [r for r in rows if r.get("iso_a2", "").upper() == iso2]

    def pop(r):
        try:
            return float(r.get("pop_max") or 0)
        except ValueError:
            return 0.0
    mine.sort(key=lambda r: (r.get("featurecla") != "Admin-0 capital", -pop(r)))
    return [(r["name"], float(r["latitude"]), float(r["longitude"])) for r in mine[:n]]


def main() -> int:
    for c in countries():
        print(f"{c.iso2}  {c.region:14} {c.name}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
