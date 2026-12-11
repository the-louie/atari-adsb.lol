"""Python mirror of atari-prg/src/mapview.c's v2 drawing (polygon fill and v2
outlines) with the same integer rules, for pixel-exact checks."""
from __future__ import annotations

import mapref

EDGES_MAX = 512


def _cdiv(a: int, b: int) -> int:
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b > 0) else -q


def _clamp16k(v: int) -> int:
    return max(-16000, min(16000, v))


def _proj(view: mapref.View, x: int, y: int) -> tuple[int, int]:
    return (view.px + (((x - view.cx) * view.kx + 0x8000) >> 16),
            view.py - (((y - view.cy) * view.ky + 0x8000) >> 16))


def fill_poly(view, rings, span) -> None:
    """span(xa, xb, y) for every filled run, as fill_poly() draws it."""
    edges = []
    ymin, ymax = 32767, -32768
    ay, byy = view.ay, view.ay + view.ah
    for ring in rings:
        lx, ly = _proj(view, *ring[-1])
        for pt in ring:
            cx, cy = _proj(view, *pt)
            # edges wholly above or below the view are left out
            if cy != ly and len(edges) < EDGES_MAX and (cy > ay or ly > ay) and (cy < byy or ly < byy):
                if cy < ly:
                    tx, bx, ty, by = cx, lx, cy, ly
                else:
                    tx, bx, ty, by = lx, cx, ly, cy
                dx = _cdiv((bx - tx) << 16, by - ty)
                top, bot = _clamp16k(ty), _clamp16k(by)
                edges.append([top, bot, (tx << 16) + 0x8000 + (top - ty) * dx, dx])
                ymin, ymax = min(ymin, top), max(ymax, bot)
            lx, ly = cx, cy
    ax, bxx = view.ax, view.ax + view.aw - 1
    ymin, ymax = max(ymin, ay), min(ymax, byy)
    for e in edges:
        if e[0] < ymin < e[1]:
            e[2] += (ymin - e[0]) * e[3]
            e[0] = ymin
    for y in range(ymin, ymax):
        xs = []
        for e in edges:
            if e[0] <= y < e[1]:
                x = e[2] >> 16
                e[2] += e[3]
                if len(xs) < 128:   # XS_MAX
                    xs.append(x)
        xs.sort()
        for a in range(0, len(xs) - 1, 2):
            xa, xb = max(xs[a], ax), min(xs[a + 1] - 1, bxx)
            if xa <= xb:
                span(xa, xb, y)


def _visible(clip, bbox) -> bool:
    return bbox[0] <= clip[2] and bbox[2] >= clip[0] and bbox[1] <= clip[3] and bbox[3] >= clip[1]


def level_for(view, m) -> int:
    """1 overview, 3 mid, 4 near (atari-prg/src/mapview.c)."""
    top_km = _cdiv((view.clip[3] - view.cy) * m.unit_m, 1000)
    return 1 if top_km > 400 else 3 if top_km > 150 else 4


def level_ok(sl: int, level: int) -> bool:
    return sl == 0 or sl == level or (sl == 2 and level != 1)


def fill_map(view, m, put, land, land2, pat, lake) -> None:
    """mv_fill_map: m is a mapv2.MapV2; pat is 4 row words or None."""
    level = level_for(view, m)
    for s in m.sections:
        if s.kind not in (1, 2) or not level_ok(s.level, level):
            continue
        for rings in s.items:
            xs = [x for r in rings for x, _ in r]
            ys = [y for r in rings for _, y in r]
            if not _visible(view.clip, (min(xs), min(ys), max(xs), max(ys))):
                continue
            c1 = land if s.kind == 1 else lake
            c2 = land2 if s.kind == 1 else lake
            p = pat if s.kind == 1 else None

            def span(xa, xb, y, c1=c1, c2=c2, p=p):
                w = p[y & 3] if p else 0
                for x in range(xa, xb + 1):
                    put(x, y, c2 if w & (0x8000 >> (x & 15)) else c1)
            fill_poly(view, rings, span)


def draw_outlines(view, m, put, borders_only: bool = False) -> None:
    """mv_draw_map for v2: shores at the level for the zoom, and borders
    (borders_only: no shores)."""
    level = level_for(view, m)
    for s in m.sections:
        if s.kind not in ((3,) if borders_only else (3, 5)) or not level_ok(s.level, level):
            continue
        for line in s.items:
            xs, ys = [x for x, _ in line], [y for _, y in line]
            if _visible(view.clip, (min(xs), min(ys), max(xs), max(ys))):
                view.draw_map([line], put)


SPECKLE = [0x8810, 0x0000, 0x2204, 0x0000]
DITHER = [0xAAAA, 0x5555, 0xAAAA, 0x5555]


def style(rez: int) -> dict:
    """mv_style for a resolution (atari-prg/src/screen.c pens)."""
    import sceneref as sr
    pen = sr.pens(rez)
    land, land2 = pen(sr.C_LAND), pen(sr.C_LAND2)
    return {"sea": pen(sr.C_BG), "land": land, "land2": land2, "lake": pen(sr.C_LAKE),
            "shore": pen(sr.C_COAST), "marker": pen(sr.C_LABEL), "alert": pen(sr.C_LABEL if rez == 1 else sr.C_ALERT),
            "pat": (DITHER if rez == 2 else SPECKLE) if land2 != land else None}


def base(view, m, W: int, H: int, rez: int, shores: bool = True) -> list[list[int]]:
    """mv_render without the markers: sea, land, lakes, shores, borders."""
    st = style(rez)
    g = [[st["sea"]] * W for _ in range(H)]

    def put(x, y, c):
        if 0 <= x < W and 0 <= y < H:
            g[y][x] = c
    fill_map(view, m, put, st["land"], st["land2"], st["pat"], st["lake"])
    if shores:
        draw_outlines(view, m, lambda x, y: put(x, y, g[y][x] | st["shore"] if 0 <= x < W and 0 <= y < H else 0))
    else:   # zoomed in: borders set in grey, no shore band
        import sceneref as sr
        draw_outlines(view, m, lambda x, y: put(x, y, sr.pens(rez)(sr.C_GROUND)), borders_only=True)
    return g


def render(view, m, W: int, H: int, rez: int, font, shores: bool = True) -> list[list[int]]:
    """mv_render: the whole layer as a W x H grid of colour indices."""
    st = style(rez)
    g = base(view, m, W, H, rez, shores)

    def put(x, y, c):
        if 0 <= x < W and 0 <= y < H:
            g[y][x] = c

    def get(x, y):
        return g[y][x] if 0 <= x < W and 0 <= y < H else 0
    detail = level_for(view, m) != 1
    for s in m.sections:
        if s.kind != 4:
            continue
        for typ, x, y, name in s.items:
            city = typ == 2
            if city and not detail and typ != 3:
                continue
            cl = view.clip
            if not (cl[0] <= x <= cl[2] and cl[1] <= y <= cl[3]):
                continue
            px, py = view.x(x), view.y(y)
            if typ == 3:   # a region's label (WORLD.MAP): the name alone, centred
                font.draw(put, px - len(name) * font.width // 2, py - font.height // 2, name, st["marker"], get=get)
                continue
            c = st["marker"] if city else st["alert"]   # airports red at every zoom
            for j in range(0 if city else -1, 2):
                if view.ay <= py + j < view.ay + view.ah:
                    for xx in range(px - (0 if city else 1), px + 2):
                        put(xx, py + j, c)
            if detail:   # airports: the IATA code before the name
                font.draw(put, px + 4, py - font.height // 2, name if city else name.split(" ")[0],
                          st["marker"], get=get)
    return g
