"""Python mirror of atari-prg/src/proj.c (integer projection), bit for bit."""
import math

COS = [round(math.cos(math.radians(d)) * 65536) for d in range(91)]
K_LAT10 = round(110574 * 2**24 / (1e6 * 10))
K_LON10 = round(111320 * 2**24 / (1e6 * 10))


def k_unit(k10: int, unit_m: int) -> int:
    """The 10 m constant scaled to the unit, rounded, as proj_init does"""
    return (k10 * 10 + unit_m // 2) // unit_m


def mulsh(a: int, k: int, s: int) -> int:
    """round(|a| * k / 2^s) with a's sign, as proj_mulsh does."""
    t = (abs(a) * k + (1 << (s - 1))) >> s
    t &= 0xFFFFFFFF
    return -t if a < 0 else t


def _cdiv(a: int, b: int) -> int:
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b > 0) else -q


def cos6(lat6: int) -> int:
    a = abs(lat6)
    d, f = divmod(a, 1000000)
    if d >= 90:
        return 0
    c0, c1 = COS[d], COS[d + 1]
    return c0 - _cdiv((c0 - c1) * f + 500000, 1000000)


class Proj:
    def __init__(self, lat0: int, lon0: int, unit_m: int = 10):
        self.lat0, self.lon0 = lat0, lon0
        self.ky = k_unit(K_LAT10, unit_m)
        self.kx = mulsh(k_unit(K_LON10, unit_m), cos6(lat0), 16)

    def point(self, lat6: int, lon6: int):
        dlon = lon6 - self.lon0
        if dlon > 180000000:
            dlon -= 360000000
        if dlon < -180000000:
            dlon += 360000000
        x, y = mulsh(dlon, self.kx, 24), mulsh(lat6 - self.lat0, self.ky, 24)
        if not (-32768 <= x <= 32767 and -32768 <= y <= 32767):
            return None
        return x, y
