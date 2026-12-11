"""Reference rasteriser for host-side checks of atari-prg/src/gfx.c: the same
Bresenham variant, so a screen dump can be compared pixel for pixel."""


def line(x0: int, y0: int, x1: int, y1: int) -> list[tuple[int, int]]:
    dx, dy = abs(x1 - x0), abs(y1 - y0)
    sx = 1 if x1 > x0 else -1
    sy = 1 if y1 > y0 else -1
    err = dx - dy
    out = []
    x, y = x0, y0
    for _ in range(max(dx, dy) + 1):
        out.append((x, y))
        e2 = 2 * err
        if e2 > -dy:
            err -= dy
            x += sx
        if e2 < dx:
            err += dx
            y += sy
    return out
