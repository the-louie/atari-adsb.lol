#!/usr/bin/env python3
"""Build SWEDEN.MAP (.MAP v2): Sweden and the neighbours in view (Norway,
Finland, Denmark, the Baltic states, northern Germany and Poland, and
the edges of Britain and Russia that a landscape view shows) with
filled land and lakes, country borders, main cities and the Swedish
airports, at an overview and a detail level, in 100 m units.

    ./mksweden.py -o ../dist/SWEDEN.MAP

Data: Natural Earth 10m (public domain) and OurAirports (public domain),
cached in .necache/.
"""
from __future__ import annotations

import argparse
import math
import sys
from pathlib import Path

import mapv2
import mkairports
import mkmap

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))   # the repo root: utils/maps/..
import fillref  # noqa: E402
import mapref  # noqa: E402

# The overview's map area per resolution: the screen less the side panel
# (atari-prg/src/panel.c, a quarter) and the status line (atari-prg/src/status.c): width,
# height, pixel aspect
SCREENS = {0: (240, 190, 1), 1: (480, 190, 2), 2: (480, 382, 1)}

LAT0, LON0 = 62.2, 17.5              # middle of Sweden: 55.3-69.1 N fits either way
UNIT_M = 100
RANGE_KM = 780                        # default view: all of Sweden, top to bottom
REGION = (-9.0, 52.5, 45.0, 72.0)     # lon min, lat min, lon max, lat max: what a
                                      # landscape whole-Sweden view shows (+/-1330 km E-W)
M_LAT = 110574.0
M_LON = 111320.0 * math.cos(math.radians(LAT0))

# Main cities, largest first within each country: name, lat, lon
CITIES = [
    ("Stockholm", 59.33, 18.07), ("Göteborg", 57.71, 11.97), ("Malmö", 55.60, 13.00),
    ("Uppsala", 59.86, 17.64), ("Umeå", 63.83, 20.26), ("Luleå", 65.58, 22.15),
    ("Sundsvall", 62.39, 17.31), ("Östersund", 63.18, 14.64), ("Kiruna", 67.86, 20.23),
    ("Oslo", 59.91, 10.75), ("Bergen", 60.39, 5.32), ("Trondheim", 63.43, 10.39),
    ("Tromsø", 69.65, 18.96), ("Helsinki", 60.17, 24.94), ("Turku", 60.45, 22.27),
    ("Oulu", 65.01, 25.47), ("København", 55.68, 12.57), ("Aarhus", 56.16, 10.20),
    ("Tallinn", 59.44, 24.75), ("Riga", 56.95, 24.11), ("Gdańsk", 54.35, 18.65),
]


def project(lon: float, lat: float) -> tuple[float, float]:
    return (lon - LON0) * M_LON / UNIT_M, (lat - LAT0) * M_LAT / UNIT_M


def box() -> tuple[float, float, float, float]:
    x0, y0 = project(REGION[0], REGION[1])
    x1, y1 = project(REGION[2], REGION[3])
    return max(x0, -32000), max(y0, -32000), min(x1, 32000), min(y1, 32000)


def clip_ring(ring, bx):
    """Sutherland-Hodgman against the region rectangle (convex)."""
    x0, y0, x1, y1 = bx
    edges = [(lambda p: p[0] >= x0, lambda a, b: _cut_x(a, b, x0)),
             (lambda p: p[0] <= x1, lambda a, b: _cut_x(a, b, x1)),
             (lambda p: p[1] >= y0, lambda a, b: _cut_y(a, b, y0)),
             (lambda p: p[1] <= y1, lambda a, b: _cut_y(a, b, y1))]
    pts = ring
    for inside, cut in edges:
        if not pts:
            break
        out = []
        prev = pts[-1]
        for cur in pts:
            if inside(cur):
                if not inside(prev):
                    out.append(cut(prev, cur))
                out.append(cur)
            elif inside(prev):
                out.append(cut(prev, cur))
            prev = cur
        pts = out
    return pts


def _cut_x(a, b, x):
    t = (x - a[0]) / (b[0] - a[0])
    return x, a[1] + t * (b[1] - a[1])


def _cut_y(a, b, y):
    t = (y - a[1]) / (b[1] - a[1])
    return a[0] + t * (b[0] - a[0]), y


def area(r) -> float:
    return abs(sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(r, r[1:] + r[:1]))) / 2


def _rings(layer: str, tol_units: float, min_area: float, bx):
    """Clipped, simplified float rings per polygon record."""
    out = []
    for rings in mkmap.read_shapefile_records(mkmap.fetch(layer)):
        lons = [p[0] for r in rings for p in r]
        lats = [p[1] for r in rings for p in r]
        if (min(lons) > REGION[2] or max(lons) < REGION[0]
                or min(lats) > REGION[3] or max(lats) < REGION[1]):
            continue
        poly = []
        for r in rings:
            pr = clip_ring([project(lo, la) for lo, la in r], bx)
            if len(pr) < 3 or area(pr) < min_area:
                continue
            pr = mkmap.simplify(pr + [pr[0]], tol_units)
            if len(pr) >= 4:
                poly.append(pr)
        if poly:
            out.append(poly)
    return out


def _ints(ring):
    ip = [(round(x), round(y)) for x, y in ring]
    return [p for i, p in enumerate(ip) if i == 0 or p != ip[i - 1]]


def polygons(rings_by_poly, tile_units: float, bx):
    """Integer polygons, each cut into tiles of tile_units so a view can
    skip whole tiles by bounding box. Even-odd within a tile still holds:
    each ring is clipped to the tile on its own."""
    out = []
    for poly in rings_by_poly:
        xs = [p[0] for r in poly for p in r]
        ys = [p[1] for r in poly for p in r]
        tx0 = math.floor(min(xs) / tile_units)
        ty0 = math.floor(min(ys) / tile_units)
        for tx in range(tx0, math.floor(max(xs) / tile_units) + 1):
            for ty in range(ty0, math.floor(max(ys) / tile_units) + 1):
                tb = (tx * tile_units, ty * tile_units, (tx + 1) * tile_units, (ty + 1) * tile_units)
                tile = []
                for r in poly:
                    c = clip_ring(r, tb)
                    if len(c) >= 3 and area(c) > 0:
                        ip = _ints(c + [c[0]])
                        if len(ip) >= 4:
                            tile.append(ip)
                if tile:
                    out.append(tile)
    return out


def coastlines(rings_by_poly, bx, run: int = 64):
    """The rings' own edges (not tile or region edges), as short runs:
    shores for the shore band and outlines."""
    out = []
    edge = 1  # a point this close to the region box lies on its cut
    for poly in rings_by_poly:
        for r in poly:
            ip = _ints(r)
            cur = []
            for a, b in zip(ip, ip[1:]):
                on_cut = (abs(a[0] - bx[0]) < edge and abs(b[0] - bx[0]) < edge) or \
                         (abs(a[0] - bx[2]) < edge and abs(b[0] - bx[2]) < edge) or \
                         (abs(a[1] - bx[1]) < edge and abs(b[1] - bx[1]) < edge) or \
                         (abs(a[1] - bx[3]) < edge and abs(b[1] - bx[3]) < edge)
                if on_cut:
                    if len(cur) >= 2:
                        out.append(cur)
                    cur = []
                    continue
                if not cur:
                    cur = [a]
                cur.append(b)
                if len(cur) >= run:
                    out.append(cur)
                    cur = [b]
            if len(cur) >= 2:
                out.append(cur)
    return out


def borders(tol_units: float, bx):
    lim = min(-bx[0], -bx[1], bx[2], bx[3])
    out = []
    for line in mkmap.read_shapefile(mkmap.fetch("borders")):
        if not any(REGION[0] <= lo <= REGION[2] and REGION[1] <= la <= REGION[3] for lo, la in line):
            continue
        pr = mkmap.simplify([project(lo, la) for lo, la in line], tol_units)
        ip = [(round(x), round(y)) for x, y in pr]
        for run in mkmap.clip_runs(ip, int(lim)):
            out += [run[i:i + 64] for i in range(0, len(run) - 1, 63)]
    return [r for r in out if len(r) >= 2]


def airports() -> list[dict]:
    return mkairports.load()


def points(bx):
    pts = []
    for r in airports():
        x, y = project(float(r["longitude_deg"]), float(r["latitude_deg"]))
        if not (bx[0] <= x <= bx[2] and bx[1] <= y <= bx[3]):
            continue   # far off the map (Easter Island on Chile's)
        # "ARN Stockholm-Arlanda": the marker shows the code, M lists the rest
        pts.append((mapv2.AIRPORT, round(x), round(y), mkairports.display_name(r)))
    for name, lat, lon in CITIES:
        x, y = project(lon, lat)
        if bx[0] <= x <= bx[2] and bx[1] <= y <= bx[3]:
            pts.append((mapv2.CITY, round(x), round(y), name))
    return pts


MID_FILL_TOL, MID_TILE, MID_COAST_TOL = 50, 2000, 30
OVER_TILE = 4000
OVER_COAST_TOL = 80


def build(name: str = "Sweden") -> mapv2.MapV2:
    bx = box()
    m = mapv2.MapV2(round(LAT0 * 1e6), round(LON0 * 1e6), UNIT_M, round(RANGE_KM * 1000 / UNIT_M),
                    name=name)
    # Overview (4-8 km a pixel): ~5 km for fill and shores, 400 km tiles
    # (few cut edges; the whole map is in view anyway, and a tile stays
    # under the Atari's 512 edges per polygon).
    land = _rings("land", 50, 2000, bx)
    lakes = _rings("lakes", 50, 2000, bx)
    m.sections.append(mapv2.Section(mapv2.LAND, mapv2.OVERVIEW, polygons(land, OVER_TILE, bx)))
    m.sections.append(mapv2.Section(mapv2.LAKE, mapv2.OVERVIEW, polygons(lakes, OVER_TILE, bx)))
    shores = land + lakes if OVER_COAST_TOL == 50 else \
        _rings("land", OVER_COAST_TOL, 2000, bx) + _rings("lakes", OVER_COAST_TOL, 2000, bx)
    m.sections.append(mapv2.Section(mapv2.COAST, mapv2.OVERVIEW, coastlines(shores, bx)))
    # Detail: ~3 km fill in 100 km tiles, so a zoomed-in view skips most by
    # bounding box; ~800 m shores drawn as a 1-2 px band over the fill's
    # edge, which hides the difference between the two.
    land = _rings("land", MID_FILL_TOL, 2000, bx)
    lakes = _rings("lakes", MID_FILL_TOL, 2000, bx)
    m.sections.append(mapv2.Section(mapv2.LAND, mapv2.MID, polygons(land, MID_TILE, bx)))
    m.sections.append(mapv2.Section(mapv2.LAKE, mapv2.MID, polygons(lakes, MID_TILE, bx)))
    land = _rings("land", 30, 2000, bx)
    lakes = _rings("lakes", 30, 2000, bx)
    m.sections.append(mapv2.Section(mapv2.LAND, mapv2.NEAR, polygons(land, 1000, bx)))
    m.sections.append(mapv2.Section(mapv2.LAKE, mapv2.NEAR, polygons(lakes, 1000, bx)))
    # Shores: ~2 km for the farther detail views (200, 320 km: about a
    # pixel), ~800 m for the nearer ones; the 800 m set drawn at 200 km
    # was half of that view's time.
    mid = _rings("land", MID_COAST_TOL, 100, bx) + _rings("lakes", MID_COAST_TOL, 100, bx)
    m.sections.append(mapv2.Section(mapv2.COAST, mapv2.MID, coastlines(mid, bx)))
    fine = _rings("land", 8, 100, bx) + _rings("lakes", 8, 100, bx)
    m.sections.append(mapv2.Section(mapv2.COAST, mapv2.NEAR, coastlines(fine, bx)))
    m.sections.append(mapv2.Section(mapv2.BORDER, mapv2.EVERY, borders(10, bx)))
    m.sections.append(mapv2.Section(mapv2.POINTS, mapv2.EVERY, points(bx)))
    return m


def add_pictures(m: mapv2.MapV2) -> None:
    """The overview pre-drawn per resolution with the pixel-exact mirror of
    atari-prg/src/mapview.c, so the Atari only unpacks it (B-51)."""
    for rez, (w, h, aspect) in SCREENS.items():
        view = mapref.View(aspect, 0, 0, w, h, 0, 0, m.range_units)
        grid = fillref.base(view, m, w, h, rez)
        pic = mapv2.Picture(rez, w, h, view.kx, view.ky, mapv2.pack_groups(mapv2.groups(grid, rez)))
        m.sections.append(mapv2.Section(mapv2.PICTURE, mapv2.EVERY, [pic]))


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("-o", "--out", type=Path, required=True)
    a = ap.parse_args(argv)
    m = build()
    add_pictures(m)
    # Airports and pictures first: the Atari shows the overview as soon as
    # they are read (a floppy takes ~15 s for the whole file)
    m.sections.sort(key=lambda s: {mapv2.POINTS: 0, mapv2.PICTURE: 1}.get(s.kind, 2))
    raw = mapv2.write(m)
    a.out.write_bytes(raw)
    for s in m.sections:
        n = sum(len(r) for poly in s.items for r in poly) if s.kind in (1, 2) else \
            sum(len(line) for line in s.items) if s.kind in (3, 5) else \
            sum(len(pic.packed) for pic in s.items) if s.kind == 6 else len(s.items)
        print(f"  kind {s.kind} level {s.level}: {len(s.items)} items, {n} points/entries",
              file=sys.stderr)
    print(f"wrote {a.out}: {len(raw)} bytes", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
