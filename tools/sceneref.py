"""Host reference for the whole ADSB.PRG screen: traffic table (mirrors
atari-prg/src/traffic.c), aircraft symbols and labels (atari-prg/src/acdraw.c) and the
status bar (atari-prg/src/status.c). Used by Hatari test checks."""
from __future__ import annotations

import struct

import gen_symbols
import projref
import raster

C_BG, C_COAST, C_LAKE, C_AIRCRAFT, C_LABEL, C_ALERT, C_GROUND, C_STATUS, C_LAND, C_LAND2, C_BOX, \
    C_ROUTE = range(12)
AF_GROUND, AF_EMERGENCY, AF_MLAT = 1, 2, 4
TRAFFIC_MAX, TRAIL_LEN, RECORD = 400, 64, 25
TRAIL_SECONDS, TRAIL_RECENT = 300, 60


PENS = {0: [0, 3, 0, 4, 8, 5, 6, 8, 1, 2, 7, 13],     # atari-prg/src/screen.c pens_low/med/high
        1: [0, 3, 0, 2, 3, 2, 3, 3, 1, 1, 0, 3],
        2: [0, 1, 0, 1, 1, 1, 1, 1, 0, 1, 0, 1]}


def pens(rez: int):
    return lambda c: PENS[rez][c]


class Traffic:
    """Slot table with the same assignment order, trails and expiry."""

    def __init__(self, stale_after: int):
        self.slots: list[dict | None] = [None] * TRAFFIC_MAX
        self.stale_after = stale_after

    def update(self, payload: bytes, now: int) -> None:
        n = payload[0]
        assert len(payload) == 3 + n * RECORD
        for i in range(n):
            r = payload[3 + i * RECORD:3 + (i + 1) * RECORD]
            icao = int.from_bytes(r[:3], "big") or 0x1000000
            x, y, alt = struct.unpack_from(">hhh", r, 11)
            slot = next((k for k, a in enumerate(self.slots) if a and a["icao"] == icao), None)
            if slot is None:
                slot = next((k for k, a in enumerate(self.slots) if a is None), None)
                if slot is None:
                    continue
                self.slots[slot] = {"icao": icao, "seen": 0, "trail": [], "x": 0, "y": 0}
            a = self.slots[slot]
            if a["seen"] and (a["x"], a["y"]) != (x, y):
                a["trail"] = [(a["x"], a["y"], (a["seen"] // 200) & 0xFFFF)] + a["trail"][:TRAIL_LEN - 1]
            a.update(cs=r[3:11].decode("latin-1").rstrip(" "), x=x, y=y, alt=alt, trk=r[17],
                     gs=r[18], flags=r[19], type=r[21:25].decode("latin-1").rstrip(" "), seen=now)

    def _slot(self, icao):
        slot = next((k for k, a in enumerate(self.slots) if a and a["icao"] == icao), None)
        if slot is None:
            slot = next((k for k, a in enumerate(self.slots) if a is None), None)
            if slot is None:
                return None
            self.slots[slot] = {"icao": icao, "seen": 0, "trail": [], "x": 0, "y": 0}
        return self.slots[slot]

    def update2(self, payload: bytes, now: int, proj: "projref.Proj") -> bool:
        """One AIRCRAFT2 part (traffic_update2); True if the update is complete."""
        part, parts, _, _, n = struct.unpack_from(">BBHHB", payload)
        assert len(payload) == 7 + n * 39 and part < parts
        for i in range(n):
            r = payload[7 + i * 39:7 + (i + 1) * 39]
            icao = int.from_bytes(r[:3], "big") or 0x1000000
            lat, lon, alt = struct.unpack_from(">iih", r, 11)
            a = self._slot(icao)
            if a is None:
                continue
            xy = proj.point(lat, lon) or (32767, 32767)
            if a["seen"] and (a["x"], a["y"]) != xy:
                a["trail"] = [(a["x"], a["y"], (a["seen"] // 200) & 0xFFFF)] + a["trail"][:TRAIL_LEN - 1]
            a.update(cs=r[3:11].decode("latin-1").rstrip(" "), x=xy[0], y=xy[1], alt=alt,
                     trk=r[21], gs=r[22], flags=r[23], type=r[25:29].decode("latin-1").rstrip(" "),
                     reg=r[29:37].decode("latin-1").rstrip(" "), squawk=int.from_bytes(r[37:39], "big"),
                     seen=now)
        return part == parts - 1

    def expire(self, now: int) -> None:
        for k, a in enumerate(self.slots):
            if a and now - a["seen"] > self.stale_after:
                self.slots[k] = None


def _cdiv(a: int, b: int) -> int:
    """C integer division (truncates toward zero)."""
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b > 0) else -q


def alt_label(alt25: int, flags: int) -> str:
    ft = alt25 * 25
    if flags & AF_GROUND:
        return "GND"
    if ft >= 10000:
        return f"FL{(ft + 50) // 100:03d}"
    return str((max(ft, 0) + 50) // 100 * 100)


def draw_aircraft(put, view, traffic: Traffic, font, pen, aspect: int, width: int, labels=True,
                  get=None, now: int = 0, dots: bool = False, hover=None, sel=None, path=None,
                  route=None):
    """Everything ac_draw_all draws. Returns the number drawn. font is the
    small (label) font; get(x, y) reads the picture: labels are ORed in
    (TEXT_OR) over their box."""
    M, drawn = 7, 0
    cl = view.clip
    taken = []

    def free(b):
        return not any(b[0] <= t[2] and b[2] >= t[0] and b[1] <= t[3] and b[3] >= t[1] for t in taken)

    def place(px, py, w, h, force=False):
        for k in [*range(4)] + ([*range(4, 8)] if force else []):
            passed, k = k >= 4, k % 4
            x = px + 8 if k == 0 else px - 8 - w if k == 1 else px - _cdiv(w, 2)
            y = py - _cdiv(h, 2) if k < 2 else py - 8 - h if k == 2 else py + 8
            x &= ~7
            b = (x - 1, y - 1, x + w, y + h)
            if b[0] < view.ax or b[1] < view.ay or b[2] >= view.ax + view.aw or b[3] >= view.ay + view.ah:
                continue
            if not passed and not free(b):
                continue
            taken.append(b)
            return x, y
        return None
    def where(a):
        if not a or not (cl[0] <= a["x"] <= cl[2] and cl[1] <= a["y"] <= cl[3]):
            return None
        px, py = view.x(a["x"]), view.y(a["y"])
        if not (view.ax + M <= px < view.ax + view.aw - M and view.ay + M <= py < view.ay + view.ah - M):
            return None
        return px, py

    for a in traffic.slots:
        if sel is not None and (not a or a["icao"] != sel):   # selected: alone
            continue
        pos = where(a)
        if not pos:
            continue
        px, py = pos
        sec = (now // 200) & 0xFFFF
        if sel is not None and route and route[1]:   # ahead: on to the destination
            view.draw_map([[(a["x"], a["y"]), route[1]]], lambda qx, qy: put(qx, qy, pen(C_ROUTE)))
        if sel is not None and route and route[0]:   # behind: from the departure
            start = path[0] if path else (a["x"], a["y"])
            view.draw_map([[route[0], start]], lambda qx, qy: put(qx, qy, pen(C_AIRCRAFT)))
        if sel is not None and path:   # its whole path as a line (mv_polyline)
            view.draw_map([path], lambda qx, qy: put(qx, qy, pen(C_AIRCRAFT)))
        for tx, ty, tt in ([] if sel is not None and path else a["trail"]):
            age = (sec - tt) & 0xFFFF
            if age > TRAIL_SECONDS:
                break
            if cl[0] <= tx <= cl[2] and cl[1] <= ty <= cl[3]:
                put(view.x(tx), view.y(ty), pen(C_AIRCRAFT if age <= TRAIL_RECENT else C_GROUND))
        if sel is not None and a["icao"] == sel:   # selected: an 11x11 square
            for d in range(-5, 6):
                for qx, qy in ((px + d, py - 5), (px + d, py + 5), (px - 5, py + d), (px + 5, py + d)):
                    put(qx, qy, pen(C_LABEL))
        if dots:   # the whole-country look: a 2x2 dot in the aircraft colour
            for qy in (py, py + 1):
                for qx in (px, px + 1):
                    put(qx, qy, pen(C_AIRCRAFT))
            drawn += 1
            continue
        f = a["flags"]
        color = pen(C_ALERT if f & AF_EMERGENCY else C_GROUND if f & AF_GROUND else C_AIRCRAFT)
        nose, left, right = gen_symbols.arrow(((a["trk"] + 8) >> 4) & 15, aspect)
        n = (px + nose[0], py + nose[1])
        lw = (px + left[0], py + left[1])
        rw = (px + right[0], py + right[1])
        for p, q in ((n, lw), (lw, (px, py)), ((px, py), rw), (rw, n)):
            for qx, qy in raster.line(*p, *q):
                put(qx, qy, color)
        taken.append((px - 6, py - 6, px + 6, py + 6))
        drawn += 1
    if not labels and hover is None:   # hover: the ICAO of the one aircraft labelled
        return drawn
    lh = font.height
    for a in traffic.slots:
        if not labels and (not a or a["icao"] != hover):
            continue
        if sel is not None and a["icao"] != sel:
            continue
        pos = where(a)
        if not pos:
            continue
        px, py = pos
        alt = alt_label(a["alt"], a["flags"])
        w = font.width * max(len(alt), len(a["cs"]))
        h = 2 * lh if a["cs"] else lh
        spot = place(px, py, w, h, force=a["icao"] == hover)
        if spot:
            lx, ly = spot
            for yy in range(ly - 1, ly + h + 1):
                for xx in range(lx - 1, lx + w + 1):
                    put(xx, yy, pen(C_BOX))
            if a["cs"]:
                font.draw(put, lx, ly, a["cs"], pen(C_LABEL), get=get)
                font.draw(put, lx, ly + lh, alt, pen(C_LABEL), get=get)
            else:
                font.draw(put, lx, ly, alt, pen(C_LABEL), get=get)
    return drawn


def panel_width(width: int) -> int:
    return width >> 2


def draw_panel(put, pen, width: int, height: int) -> None:
    """panel_draw: the left quarter's background and its right edge."""
    w = panel_width(width)
    for y in range(height):
        for x in range(w - 1):
            put(x, y, pen(C_BOX))
        put(w - 1, y, pen(C_LABEL))


def draw_airspace(put, font, pen, width: int, height: int, traffic: Traffic, view, get) -> None:
    """panel_airspace: font is the small font; get reads the picture (white
    text is ORed in)."""
    w = panel_width(width)
    lh = font.height + 1
    x = 8 if font.width == 8 else 3
    cols = min((w - x - 3) // font.width, 26)
    y = 3
    font.draw(put, x, y, "AIRSPACE", pen(C_LABEL), get=get)
    y += lh + 3
    rows = min((height - (y + 4 * lh + 6)) // lh, 12)
    cl = view.clip
    top, in_view = [], 0

    def alt(a):
        return -32768 if a["flags"] & AF_GROUND else a["alt"]
    for a in traffic.slots:
        if not a or not (cl[0] <= a["x"] <= cl[2] and cl[1] <= a["y"] <= cl[3]):
            continue
        in_view += 1
        j = len(top)
        while j > 0 and alt(top[j - 1]) < alt(a):
            j -= 1
        if j < rows:
            top.insert(j, a)
            del top[rows:]

    def counted(name, n):
        return name + str(n).rjust(cols - len(name))
    count = sum(1 for a in traffic.slots if a)
    font.draw(put, x, y, counted("In feed", count), pen(C_LABEL), get=get)
    y += lh
    font.draw(put, x, y, counted("In view", in_view), pen(C_LABEL), get=get)
    y += lh + 3
    for sx in range(2, w - 3):
        put(sx, y, pen(C_GROUND))
    y += 3
    font.draw(put, x, y, "FLIGHT  TYPE  FL  KT" if cols >= 21 else "FLIGHT  TYPE  FL" if cols >= 17
              else "FLIGHT   FL", pen(C_LABEL), get=get)
    y += lh
    for a in top:
        name = (a["cs"] or f"{a['icao'] & 0xFFFFFF:06X}").ljust(8)
        if cols >= 17:
            name += a["type"].ljust(5)
        if a["flags"] & AF_GROUND:
            name += "GND"
        else:
            name += f"{min(max(_cdiv(a['alt'] * 25 + 50, 100), 0), 999):03d}"
        if cols >= 21:
            name += f" {a['gs'] * 4:03d}"
        if a["flags"] & AF_EMERGENCY:
            font.draw(put, x, y, name, pen(C_ALERT))
        else:
            font.draw(put, x, y, name, pen(C_LABEL), get=get)
        y += lh


def draw_details(put, font, pen, width: int, height: int, a: dict, view, unit_m: int, now: int,
                 get) -> None:
    """panel_details for one aircraft (a: icao cs type x y alt trk gs flags
    vrate has_ll lat6 lon6 seen)."""
    import math
    w = panel_width(width)
    lh = font.height + 1
    x = 8 if font.width == 8 else 3
    cols = min((w - x - 3) // font.width, 26)
    hexs = f"{a['icao'] & 0xFFFFFF:06X}"
    y = 3
    font.draw(put, x, y, a["cs"] or hexs, pen(C_LABEL), get=get)
    font.draw(put, w - font.width - 4, y, "X", pen(C_LABEL), get=get)   # closes the pane
    y += lh + 3
    for sx in range(2, w - 3):
        put(sx, y, pen(C_GROUND))
    y += 3

    def line(name, value):
        nonlocal y
        font.draw(put, x, y, name + value.rjust(cols - len(name)), pen(C_LABEL), get=get)
        y += lh
    route = a.get("route") or ("???", "???")
    line("From", route[0])
    line("To", route[1])
    line("Hex", hexs)
    line("Type", a["type"] or "-")
    if a.get("reg"):
        line("Reg", a["reg"])
    if a.get("squawk", 0xFFFF) != 0xFFFF:
        line("Squawk", f"{a['squawk']:04d}")
    if a["flags"] & AF_GROUND:
        line("Alt", "GND")
    else:
        ft = _cdiv(a["alt"] * 25 + 50, 100) * 100
        line("Alt", f"{max(ft, 0)}ft")
    vs = a["vrate"]
    line("V/S", ("-" if vs < 0 else "+" if vs > 0 else " ") + f"{abs(vs) * 100}fpm")
    line("Speed", f"{a['gs'] * 4}kt")
    line("Track", f"{(a['trk'] * 360 + 128) // 256 % 360:03d}\xf8")

    def deg(v6, pos, neg):
        milli = (abs(v6) + 500) // 1000
        return f"{milli // 1000}.{milli % 1000:03d}{neg if v6 < 0 else pos}"
    if a["has_ll"]:
        line("Lat", deg(a["lat6"], "N", "S"))
        line("Lon", deg(a["lon6"], "E", "W"))
    d = math.isqrt((a["x"] - view.cx) ** 2 + (a["y"] - view.cy) ** 2)
    line("Dist", f"{(d * unit_m + 500) // 1000}km")
    line("Seen", f"{(now - a['seen']) // 200}s")
    if a["flags"] & AF_EMERGENCY:
        font.draw(put, x, y, "EMERGENCY", pen(C_ALERT))
    elif a["flags"] & AF_MLAT:
        font.draw(put, x, y, "MLAT", pen(C_LABEL), get=get)


def draw_status(put, font, pen, width: int, height: int, msg: str, right: str, place: str = ""):
    msg = msg or place
    h = font.height + 2
    y = height - h
    for yy in range(y, height):
        for x in range(width):
            put(x, yy, pen(C_BG))
    for x in range(width):
        put(x, y, pen(C_LABEL))
    rx = width - 8 * len(right) - 4
    font.draw(put, rx, y + 2, right, pen(C_STATUS))
    room = (rx - 4 - 8) // 8
    font.draw(put, 4, y + 2, msg[:min(room, 64)], pen(C_STATUS))   # status_t.msg holds 64


# --- mouse.c ------------------------------------------------------------------

CURSOR_MASK = [0xC000, 0xE000, 0xF000, 0xF800, 0xFC00, 0xFE00, 0xFF00, 0xFF80,
               0xFFC0, 0xFE00, 0xEF00, 0xCF00, 0x8780, 0x0780, 0x0380, 0x0000]
CURSOR_INK = [0x0000, 0x4000, 0x6000, 0x7000, 0x7800, 0x7C00, 0x7E00, 0x7F00,
              0x7C00, 0x6C00, 0x4600, 0x0600, 0x0300, 0x0300, 0x0000, 0x0000]


def draw_cursor(put, x: int, y: int, rez: int, width: int, height: int) -> None:
    """cursor_draw: the GEM arrow, white with a dark edge, tip at (x, y)."""
    pen = pens(rez)
    fill, edge = (0, 1) if rez == 2 else (pen(C_LABEL), pen(C_BOX))
    for r in range(min(16, height - y)):
        for c in range(min(16, width - x)):
            bit = 0x8000 >> c
            if CURSOR_INK[r] & bit:
                put(x + c, y + r, fill)
            elif CURSOR_MASK[r] & bit:
                put(x + c, y + r, edge)


# --- ui.c widgets ------------------------------------------------------------

class UI:
    """Mirrors atari-prg/src/ui.c drawing."""

    BUSY = [(0, -6), (4, -4), (6, 0), (4, 4), (0, 6), (-4, 4), (-6, 0), (-4, -4)]

    def __init__(self, put, font, pen, aspect_y: int):
        self.put, self.font, self.pen, self.ay = put, font, pen, aspect_y
        self.fg, self.bg = pen(C_STATUS), pen(C_BG)
        self.lh = font.height + 2

    def fill(self, x, y, w, h, c):
        for r in range(h):
            for xx in range(x, x + w):
                self.put(xx, y + r, c)

    def frame(self, x, y, w, h, c):
        for xx in range(x, x + w):
            self.put(xx, y, c)
            self.put(xx, y + h - 1, c)
        for yy in range(y, y + h):
            self.put(x, yy, c)
            self.put(x + w - 1, yy, c)

    def box(self, x, y, w, h, title):
        self.fill(x, y, w, h, self.bg)
        self.frame(x, y, w, h, self.fg)
        if title is None:
            return y + 4
        self.font.draw(self.put, x + 6, y + 3, title, self.fg)
        for xx in range(x, x + w):
            self.put(xx, y + self.font.height + 5, self.fg)
        return y + self.font.height + 8

    def list(self, x, y, w, count, sel, top, rows, items, right=None):
        for i in range(rows):
            n = top + i
            if n >= count:
                break
            ry, ink = y + i * self.lh, self.fg
            if n == sel:
                self.fill(x, ry, w, self.lh, self.fg)
                ink = self.bg
            self.font.draw(self.put, x + 4, ry + 1, items[n], ink)
            if right and right[n]:
                self.font.draw(self.put, x + w - 4 - 8 * len(right[n]), ry + 1, right[n], ink)

    def field(self, x, y, w, text, masked):
        self.fill(x, y, w, self.lh + 2, self.bg)
        self.frame(x, y, w, self.lh + 2, self.fg)
        room = (w - 8) // 8 - 1
        shown = text[max(0, len(text) - room):]
        if masked:
            shown = "*" * len(shown)
        self.font.draw(self.put, x + 4, y + 2, shown + "_", self.fg)

    def buttons(self, x, y, labels, sel):
        for i, lab in enumerate(labels):
            w = 8 * len(lab) + 16
            if i == sel:
                self.fill(x, y, w, self.lh + 2, self.fg)
            else:
                self.frame(x, y, w, self.lh + 2, self.fg)
            self.font.draw(self.put, x + 8, y + 2, lab, self.bg if i == sel else self.fg)
            x += w + 8

    def busy(self, x, y, step):
        self.fill(x - 7, y - 7, 15, 15, self.bg)
        for i in range(4):
            k = (step + i) & 7
            dx, dy = self.BUSY[k]
            dy = int(dy / self.ay)          # C truncates toward zero
            c = self.fg if i == 3 else self.pen(C_LABEL)
            for px, py in raster.line(x, y, x + dx, y + dy):
                self.put(px, py, c)
