"""Host reference for atari-prg/src/clip.c + atari-prg/src/mapview.c: the same integer
arithmetic, so a rendered map can be checked pixel for pixel."""
from __future__ import annotations

import struct
from pathlib import Path

import raster

LEFT, RIGHT, TOP, BOTTOM = 1, 2, 4, 8


def _trunc_div(a: int, b: int) -> int:
    """C division: truncates toward zero."""
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b > 0) else -q


def _outcode(x, y, r):
    c = 0
    if x < r[0]:
        c |= LEFT
    elif x > r[2]:
        c |= RIGHT
    if y < r[1]:
        c |= TOP
    elif y > r[3]:
        c |= BOTTOM
    return c


def _lerp(a, b, num, den):
    d = abs(b - a)
    q = (d * num + den // 2) // den
    return a + q if b > a else a - q


def clip_line(ax, ay, bx, by, r):
    ox0, oy0, ox1, oy1 = ax, ay, bx, by
    x0, y0, x1, y1 = ax, ay, bx, by
    c0, c1 = _outcode(x0, y0, r), _outcode(x1, y1, r)
    while True:
        if not (c0 | c1):
            return x0, y0, x1, y1
        if c0 & c1:
            return None
        c = c0 or c1
        if c & (LEFT | RIGHT):
            x = r[0] if c & LEFT else r[2]
            y = _lerp(oy0, oy1, abs(x - ox0), abs(ox1 - ox0))
        else:
            y = r[1] if c & TOP else r[3]
            x = _lerp(ox0, ox1, abs(y - oy0), abs(oy1 - oy0))
        if c == c0:
            x0, y0 = x, y
            c0 = _outcode(x0, y0, r)
        else:
            x1, y1 = x, y
            c1 = _outcode(x1, y1, r)


def _s16(v):
    return (v + 0x8000) % 0x10000 - 0x8000


class View:
    def __init__(self, aspect_y, ax, ay, aw, ah, cx, cy, range_dam):
        self.ax, self.ay, self.aw, self.ah = ax, ay, aw, ah
        self.px, self.py = ax + aw // 2, ay + ah // 2
        self.cx, self.cy = cx, cy
        min_range = _trunc_div((ah // 2) << 16, 16383) + 1
        self.ky = max(_trunc_div((ah // 2) << 16, max(range_dam, min_range)), 1)
        self.kx = self.ky * aspect_y
        hw = min(_trunc_div((self.px - ax) << 16, self.kx), 32767)
        hh = min(_trunc_div((self.py - ay) << 16, self.ky), 32767)
        cl = lambda v: max(-32768, min(32767, v))  # noqa: E731
        self.clip = (cl(cx - hw), cl(cy - hh), cl(cx + hw), cl(cy + hh))

    def x(self, x):
        return _s16(self.px + _s16(((_s16(x - self.cx) * self.kx + 0x8000) >> 16)))

    def y(self, y):
        return _s16(self.py - _s16(((_s16(y - self.cy) * self.ky + 0x8000) >> 16)))

    def draw_map(self, polylines, put):
        x0, x1 = self.ax, self.ax + self.aw - 1
        y0, y1 = self.ay, self.ay + self.ah - 1
        inb = lambda v, lo, hi: max(lo, min(hi, v))  # noqa: E731
        for pts in polylines:
            have, prev = False, (0, 0)
            for (ax, ay), (bx, by) in zip(pts, pts[1:]):
                c = clip_line(ax, ay, bx, by, self.clip)
                if c is None:
                    have = False
                    continue
                a, b, cc, d = c
                start = prev if have and (a, b) == (ax, ay) else (inb(self.x(a), x0, x1), inb(self.y(b), y0, y1))
                end = (inb(self.x(cc), x0, x1), inb(self.y(d), y0, y1))
                if start != end or not have:
                    for px, py in raster.line(*start, *end):
                        put(px, py)
                prev, have = end, (cc, d) == (bx, by)


def read_map(path: str | Path) -> list[list[tuple[int, int]]]:
    data = Path(path).read_bytes()
    count = struct.unpack_from(">H", data, 16)[0]
    off, out = 18, []
    for _ in range(count):
        n = struct.unpack_from(">H", data, off)[0]
        off += 2
        out.append([struct.unpack_from(">hh", data, off + 4 * i) for i in range(n)])
        off += 4 * n
    return out
