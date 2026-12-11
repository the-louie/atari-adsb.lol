#!/usr/bin/env python3
"""Build an Atari .MAP file: Natural Earth coastlines + lakes, projected
around a centre point and reduced to a size a Mega STE can redraw quickly.

All projection and simplification happens here so the Atari only ever
handles signed 16-bit integers.

    ./mkmap.py --lat 59.3293 --lon 18.0686 --range 200 -o ../dist/STHLM.MAP
"""
from __future__ import annotations

import argparse
import io
import math
import struct
import sys
import urllib.request
import zipfile
from pathlib import Path

import atarist

CACHE = Path(__file__).resolve().parent / ".necache"
BASE = "https://naciscdn.org/naturalearth"

LAYERS = {
    "coastline": "{b}/10m/physical/ne_10m_coastline.zip",
    "lakes": "{b}/10m/physical/ne_10m_lakes.zip",
    "rivers": "{b}/10m/physical/ne_10m_rivers_lake_centerlines.zip",
    "land": "{b}/10m/physical/ne_10m_land.zip",
    "borders": "{b}/10m/cultural/ne_10m_admin_0_boundary_lines_land.zip",
    "countries": "{b}/10m/cultural/ne_10m_admin_0_countries.zip",
    "places": "{b}/10m/cultural/ne_10m_populated_places_simple.zip",
}

# Metres per degree, good to ~0.2% over a 200 km window.
M_PER_DEG_LAT = 110574.0


def fetch(layer: str, ext: str = "shp") -> bytes | None:
    """Download (and cache) a Natural Earth layer, returning its .shp bytes
    (or its .dbf: the attributes, one record per shape)."""
    CACHE.mkdir(exist_ok=True)
    cached = CACHE / f"{layer}.{ext}"
    if cached.exists():
        return cached.read_bytes()
    url = LAYERS[layer].format(b=BASE)
    try:
        sys.stderr.write(f"  fetching {layer} ... ")
        sys.stderr.flush()
        with urllib.request.urlopen(url, timeout=120) as r:
            blob = r.read()
        with zipfile.ZipFile(io.BytesIO(blob)) as z:
            for e in ("shp", "dbf"):
                name = next((n for n in z.namelist() if n.lower().endswith("." + e)), None)
                if name:
                    (CACHE / f"{layer}.{e}").write_bytes(z.read(name))
        sys.stderr.write(f"ok ({cached.stat().st_size // 1024} KiB)\n")
        return cached.read_bytes()
    except Exception as exc:  # noqa: BLE001 - layer is optional, keep going
        sys.stderr.write(f"FAILED ({exc})\n")
        return None


def read_shapefile(data: bytes) -> list[list[tuple[float, float]]]:
    """Parse polyline/polygon parts out of a shapefile. Returns lon/lat rings.

    Shapefile record headers are big-endian; record contents are little-endian.
    Polyline (3) and Polygon (5) share an identical parts/points layout, so a
    single reader covers both.
    """
    out: list[list[tuple[float, float]]] = []
    pos, end = 100, len(data)
    while pos + 8 <= end:
        _num, clen = struct.unpack_from(">ii", data, pos)
        pos += 8
        body, pos = pos, pos + clen * 2
        (shp,) = struct.unpack_from("<i", data, body)
        if shp not in (3, 5, 13, 15, 23, 25):
            continue
        nparts, npts = struct.unpack_from("<ii", data, body + 36)
        poff = body + 44
        parts = list(struct.unpack_from(f"<{nparts}i", data, poff))
        xoff = poff + nparts * 4
        parts.append(npts)
        for i in range(nparts):
            a, b = parts[i], parts[i + 1]
            if b - a < 2:
                continue
            coords = struct.unpack_from(f"<{(b - a) * 2}d", data, xoff + a * 16)
            out.append(list(zip(coords[0::2], coords[1::2])))
    return out


def read_shapefile_records(data: bytes) -> list[list[list[tuple[float, float]]]]:
    """Like read_shapefile, but keeps each record's parts together: a
    polygon's outer ring and its holes, needed for even-odd filling."""
    out = []
    pos, end = 100, len(data)
    while pos + 8 <= end:
        _num, clen = struct.unpack_from(">ii", data, pos)
        pos += 8
        body, pos = pos, pos + clen * 2
        (shp,) = struct.unpack_from("<i", data, body)
        if shp not in (3, 5, 13, 15, 23, 25):
            continue
        nparts, npts = struct.unpack_from("<ii", data, body + 36)
        poff = body + 44
        parts = list(struct.unpack_from(f"<{nparts}i", data, poff)) + [npts]
        xoff = poff + nparts * 4
        rings = []
        for i in range(nparts):
            a, b = parts[i], parts[i + 1]
            if b - a >= 2:
                coords = struct.unpack_from(f"<{(b - a) * 2}d", data, xoff + a * 16)
                rings.append(list(zip(coords[0::2], coords[1::2])))
        if rings:
            out.append(rings)
    return out


def simplify(pts: list[tuple[float, float]], tol: float) -> list[tuple[float, float]]:
    """Iterative Douglas-Peucker (no recursion limit worries on big rings)."""
    if len(pts) < 3:
        return pts
    keep = [False] * len(pts)
    keep[0] = keep[-1] = True
    stack = [(0, len(pts) - 1)]
    while stack:
        i, j = stack.pop()
        if j <= i + 1:
            continue
        ax, ay = pts[i]
        bx, by = pts[j]
        dx, dy = bx - ax, by - ay
        nrm = math.hypot(dx, dy)
        best, bidx = -1.0, -1
        for k in range(i + 1, j):
            px, py = pts[k]
            if nrm == 0.0:
                d = math.hypot(px - ax, py - ay)
            else:
                d = abs(dy * px - dx * py + bx * ay - by * ax) / nrm
            if d > best:
                best, bidx = d, k
        if best > tol and bidx > 0:
            keep[bidx] = True
            stack.append((i, bidx))
            stack.append((bidx, j))
    return [p for p, k in zip(pts, keep) if k]


def clip_runs(
    pts: list[tuple[int, int]], lim: int
) -> list[list[tuple[int, int]]]:
    """Clip a projected polyline to the +/-lim box, returning the runs inside.

    Uses Liang-Barsky per segment, so every emitted point genuinely lies within
    the box. Filtering on endpoints alone is not enough: a segment with one end
    inside can have its other end thousands of km away, which overflows the
    int16 the Atari reads.
    """

    def clip_seg(
        a: tuple[int, int], b: tuple[int, int]
    ) -> tuple[tuple[int, int], tuple[int, int], float] | None:
        x0, y0 = a
        x1, y1 = b
        dx, dy = x1 - x0, y1 - y0
        t0, t1 = 0.0, 1.0
        for pp, qq in ((-dx, x0 + lim), (dx, lim - x0),
                       (-dy, y0 + lim), (dy, lim - y0)):
            if pp == 0:
                if qq < 0:
                    return None          # parallel and outside
            else:
                r = qq / pp
                if pp < 0:
                    if r > t1:
                        return None
                    t0 = max(t0, r)
                else:
                    if r < t0:
                        return None
                    t1 = min(t1, r)
        return (
            (round(x0 + t0 * dx), round(y0 + t0 * dy)),
            (round(x0 + t1 * dx), round(y0 + t1 * dy)),
            t1,
        )

    runs: list[list[tuple[int, int]]] = []
    cur: list[tuple[int, int]] = []

    def flush() -> None:
        nonlocal cur
        if len(cur) >= 2:
            runs.append(cur)
        cur = []

    for a, b in zip(pts, pts[1:]):
        seg = clip_seg(a, b)
        if seg is None:
            flush()
            continue
        ca, cb, t1 = seg
        if not cur or cur[-1] != ca:
            flush()
            cur = [ca]
        cur.append(cb)
        if t1 < 1.0:
            flush()                      # the line left the box here
    flush()

    out: list[list[tuple[int, int]]] = []
    for r in runs:
        dedup = [p for i, p in enumerate(r) if i == 0 or p != r[i - 1]]
        if len(dedup) >= 2:
            out.append(dedup)
    return out


def name_trailer(name: str | None) -> bytes:
    """Optional NAME trailer (PROTOCOL.md). The Atari's character set
    matches code page 437 for the Swedish letters (å 0x86, ä 0x84, ö 0x94)."""
    if not name:
        return b""
    raw = atarist.encode(name)[:40]
    return b"NAME" + bytes([len(raw)]) + raw


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Build an Atari .MAP file")
    ap.add_argument("--lat", type=float, required=True, help="centre latitude")
    ap.add_argument("--lon", type=float, required=True, help="centre longitude")
    ap.add_argument("--range", type=float, default=200.0, help="range in km")
    ap.add_argument("--tol", type=float, default=600.0,
                    help="simplification tolerance in metres")
    ap.add_argument("--no-lakes", action="store_true")
    ap.add_argument("--rivers", action="store_true")
    ap.add_argument("--name", help="display name stored in the map, e.g. 'ARN Stockholm-Arlanda'")
    ap.add_argument("-o", "--out", required=True, type=Path)
    a = ap.parse_args(argv)

    m_per_deg_lon = 111320.0 * math.cos(math.radians(a.lat))
    # Clip a little beyond the range so panning/zoom-out still has coastline.
    lim_m = a.range * 1000.0 * 1.6
    lim_dam = min(int(lim_m / 10.0), 32000)
    dlat = lim_m / M_PER_DEG_LAT
    dlon = lim_m / m_per_deg_lon

    layers = ["coastline"] + ([] if a.no_lakes else ["lakes"])
    if a.rivers:
        layers.append("rivers")

    polylines: list[list[tuple[int, int]]] = []
    has_lakes = False
    sys.stderr.write(f"centre {a.lat:.4f},{a.lon:.4f}  range {a.range:g} km\n")

    for layer in layers:
        shp = fetch(layer)
        if shp is None:
            continue
        rings = read_shapefile(shp)
        kept = 0
        for ring in rings:
            # Cheap bbox reject in degrees before doing any real work.
            lons = [p[0] for p in ring]
            lats = [p[1] for p in ring]
            if (min(lons) > a.lon + dlon or max(lons) < a.lon - dlon
                    or min(lats) > a.lat + dlat or max(lats) < a.lat - dlat):
                continue
            proj = [
                ((lo - a.lon) * m_per_deg_lon, (la - a.lat) * M_PER_DEG_LAT)
                for lo, la in ring
            ]
            proj = simplify(proj, a.tol)
            dam = [(int(round(x / 10.0)), int(round(y / 10.0))) for x, y in proj]
            dam = [p for i, p in enumerate(dam) if i == 0 or p != dam[i - 1]]
            for run in clip_runs(dam, lim_dam):
                polylines.append(run)
                kept += 1
        sys.stderr.write(f"  {layer}: {kept} polylines kept\n")
        if layer == "lakes" and kept:
            has_lakes = True

    if not polylines:
        sys.stderr.write("ERROR: no map features near that centre point\n")
        return 1

    body = bytearray()
    for run in polylines:
        body += struct.pack(">H", len(run))
        for x, y in run:
            if not (-32768 <= x <= 32767 and -32768 <= y <= 32767):
                raise SystemExit(f"internal error: point {x},{y} exceeds int16")
            body += struct.pack(">hh", x, y)

    hdr = struct.pack(
        ">4sBBiiHH", b"AMAP", 1, 1 if has_lakes else 0,
        int(round(a.lat * 1e6)), int(round(a.lon * 1e6)),
        int(a.range * 100), len(polylines),
    )
    a.out.parent.mkdir(parents=True, exist_ok=True)
    a.out.write_bytes(hdr + body + name_trailer(a.name))

    npts = sum(len(r) for r in polylines)
    sys.stderr.write(
        f"\nwrote {a.out}\n  {len(polylines)} polylines, {npts} points, "
        f"{len(hdr) + len(body)} bytes\n"
    )
    if len(hdr) + len(body) > 200_000:
        sys.stderr.write("  NOTE: large map; raise --tol to speed up redraw\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
