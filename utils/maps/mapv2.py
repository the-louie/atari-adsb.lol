"""Write and read .MAP version 2 (PROTOCOL.md "Map file v2")."""
from __future__ import annotations

import struct
from dataclasses import dataclass, field

import atarist

LAND, LAKE, BORDER, POINTS, COAST, PICTURE = 1, 2, 3, 4, 5, 6
EVERY, OVERVIEW, DETAIL, MID, NEAR = 0, 1, 2, 3, 4
AIRPORT, CITY, REGION = 1, 2, 3   # REGION: a map picker region's label (WORLD.MAP)


@dataclass
class Section:
    kind: int
    level: int
    items: list            # polygons: [[ring, ...]], lines: [points], points: [(type, x, y, name)],
                           # pictures: [Picture]


@dataclass
class Picture:
    """A pre-drawn layer for one resolution: the view with its centre at the
    map centre, area (0, 0, w, h) and scale kx, ky (atari-prg/src/mapview.h)."""
    rez: int
    w: int
    h: int
    kx: int
    ky: int
    packed: bytes          # pack_groups() of groups()


def groups(grid, rez: int) -> list[bytes]:
    """Colour indices (grid[y][x]) as the screen holds them: 16-pixel groups
    left to right, rows top to bottom, each group one big-endian word per
    plane (leftmost pixel in bit 15)."""
    n = (4, 2, 1)[rez]
    out = []
    for row in grid:
        for g in range(0, len(row), 16):
            words = []
            for p in range(n):
                w = 0
                for x in range(16):
                    w = (w << 1) | ((row[g + x] >> p) & 1)
                words.append(w)
            out.append(struct.pack(f">{n}H", *words))
    return out


def pack_groups(gs: list[bytes]) -> bytes:
    """Run-length groups, word-aligned: a signed big-endian control word
    n >= 0 then n+1 groups as they are; n < 0 then one group repeated 1-n
    times. Runs of 2 or more repeat."""
    out, i, lit = bytearray(), 0, []

    def flush():
        while lit:
            chunk = lit[:32767]
            out.extend(struct.pack(">h", len(chunk) - 1))
            out.extend(b"".join(chunk))
            del lit[:32767]
    while i < len(gs):
        j = i
        while j < len(gs) and j - i < 32767 and gs[j] == gs[i]:
            j += 1
        if j - i >= 2:
            flush()
            out.extend(struct.pack(">h", 1 - (j - i)))
            out.extend(gs[i])
            i = j
        else:
            lit.append(gs[i])
            i += 1
    flush()
    return bytes(out)


def unpack_groups(data: bytes, size: int, group: int) -> bytes:
    """The screen bytes back: size bytes of groups of `group` bytes."""
    out, i = bytearray(), 0
    while len(out) < size:
        n = struct.unpack_from(">h", data, i)[0]
        i += 2
        if n >= 0:
            out += data[i:i + (n + 1) * group]
            i += (n + 1) * group
        else:
            out += data[i:i + group] * (1 - n)
            i += group
    return bytes(out[:size])


@dataclass
class MapV2:
    lat6: int
    lon6: int
    unit_m: int
    range_units: int
    sections: list[Section] = field(default_factory=list)
    name: str | None = None


def _pts(points) -> bytes:
    for x, y in points:
        if not (-32768 <= x <= 32767 and -32768 <= y <= 32767):
            raise ValueError(f"point {x},{y} exceeds int16")
    return struct.pack(">H", len(points)) + b"".join(struct.pack(">hh", x, y) for x, y in points)


def _payload(s: Section) -> bytes:
    out = bytearray(struct.pack(">H", len(s.items)))
    if s.kind in (LAND, LAKE):
        for rings in s.items:
            xs = [x for r in rings for x, _ in r]
            ys = [y for r in rings for _, y in r]
            out += struct.pack(">Hhhhh", len(rings), min(xs), min(ys), max(xs), max(ys))
            for r in rings:
                out += _pts(r)
    elif s.kind in (BORDER, COAST):
        for line in s.items:
            pts = _pts(line)   # checks the int16 range first
            xs, ys = [x for x, _ in line], [y for _, y in line]
            out += struct.pack(">hhhh", min(xs), min(ys), max(xs), max(ys)) + pts
    elif s.kind == PICTURE:   # one a section: the packed data runs to its end
        for pic in s.items[:1]:
            out += struct.pack(">HHHhh", pic.rez, pic.w, pic.h, pic.kx, pic.ky) + pic.packed
    else:
        for typ, x, y, name in s.items:
            raw = atarist.encode(name)[:30]
            out += struct.pack(">BBhh", typ, len(raw), x, y) + raw + (b"\0" if len(raw) % 2 else b"")
    return bytes(out)


def write(m: MapV2) -> bytes:
    body = bytearray()
    for s in m.sections:
        p = _payload(s)
        body += struct.pack(">BBHI", s.kind, s.level, 0, len(p)) + p
    hdr = struct.pack(">4sBBiiHHH", b"AMAP", 2, 0, m.lat6, m.lon6, m.unit_m, m.range_units,
                      len(m.sections))
    trailer = b""
    if m.name:
        raw = atarist.encode(m.name)[:40]
        trailer = b"NAME" + bytes([len(raw)]) + raw
    return hdr + bytes(body) + trailer


def read(data: bytes) -> MapV2:
    magic, ver, _, lat6, lon6, unit, rng, count = struct.unpack_from(">4sBBiiHHH", data)
    if magic != b"AMAP" or ver != 2:
        raise ValueError("not a v2 map")
    m = MapV2(lat6, lon6, unit, rng)
    off = 20

    def pts(o):
        n = struct.unpack_from(">H", data, o)[0]
        return [struct.unpack_from(">hh", data, o + 2 + 4 * i) for i in range(n)], o + 2 + 4 * n

    for _ in range(count):
        kind, level, _, length = struct.unpack_from(">BBHI", data, off)
        o, end = off + 8, off + 8 + length
        n = struct.unpack_from(">H", data, o)[0]
        o += 2
        items = []
        for _ in range(n):
            if kind in (LAND, LAKE):
                rings_n = struct.unpack_from(">H", data, o)[0]
                o += 10
                rings = []
                for _ in range(rings_n):
                    r, o = pts(o)
                    rings.append(r)
                items.append(rings)
            elif kind in (BORDER, COAST):
                line, o = pts(o + 8)
                items.append(line)
            elif kind == PICTURE:
                items.append(Picture(*struct.unpack_from(">HHHhh", data, o), data[o + 10:end]))
                o = end
            else:
                typ, ln, x, y = struct.unpack_from(">BBhh", data, o)
                items.append((typ, x, y, atarist.decode(data[o + 6:o + 6 + ln])))
                o += 6 + ln + (ln % 2)
        assert o == end, (kind, o, end)
        m.sections.append(Section(kind, level, items))
        off = end
    if data[off:off + 4] == b"NAME":
        m.name = atarist.decode(data[off + 5:off + 5 + data[off + 4]])
    return m
