/* Cohen-Sutherland in int16 map space. Every delta fits in 16 bits
 * unsigned, so |dx| * |dist to edge| fits in an unsigned long and each
 * edge crossing is one exact, rounded unsigned divide (68000-safe via
 * libgcc's __udivsi3; signed 64-bit would need 68020 code). Most segments
 * never divide: they are trivially accepted or rejected. */
#include "clip.h"

enum { LEFT = 1, RIGHT = 2, TOP = 4, BOTTOM = 8 };

static inline int outcode(long x, long y, const cliprect *r)
{
    int c = 0;
    if (x < r->x0) c |= LEFT;
    else if (x > r->x1) c |= RIGHT;
    if (y < r->y0) c |= TOP;
    else if (y > r->y1) c |= BOTTOM;
    return c;
}

/* a + (b - a) * num / den, rounded, where 0 <= num <= den <= 65535 */
static long lerp(long a, long b, unsigned long num, unsigned long den)
{
    unsigned long d = b > a ? (unsigned long)(b - a) : (unsigned long)(a - b);
    unsigned long q = (d * num + den / 2) / den;
    return b > a ? a + (long)q : a - (long)q;
}

int clip_line(short *ax, short *ay, short *bx, short *by, const cliprect *r)
{
    /* Fast paths in 16 bits: most map segments are wholly inside or wholly
     * off one side of the view. */
    {
        short a = *ax, b = *bx, c = *ay, d = *by;
        if (a >= r->x0 && a <= r->x1 && b >= r->x0 && b <= r->x1 && c >= r->y0 && c <= r->y1 &&
            d >= r->y0 && d <= r->y1)
            return 1;
        if ((a < r->x0 && b < r->x0) || (a > r->x1 && b > r->x1) || (c < r->y0 && d < r->y0) ||
            (c > r->y1 && d > r->y1))
            return 0;
    }
    /* Crossings are always interpolated along the original segment
     * (ox0..ox1), never from an already-rounded crossing, so rounding
     * errors do not compound when a segment crosses two edges. */
    const long ox0 = *ax, oy0 = *ay, ox1 = *bx, oy1 = *by;
    long x0 = ox0, y0 = oy0, x1 = ox1, y1 = oy1;
    int c0 = outcode(x0, y0, r), c1 = outcode(x1, y1, r);

    for (;;) {
        int c;
        long x, y;
        if (!(c0 | c1)) break;
        if (c0 & c1) return 0;
        c = c0 ? c0 : c1;
        if (c & (LEFT | RIGHT)) {
            x = c & LEFT ? r->x0 : r->x1;
            y = lerp(oy0, oy1, (unsigned long)(x > ox0 ? x - ox0 : ox0 - x),
                     (unsigned long)(ox1 > ox0 ? ox1 - ox0 : ox0 - ox1));
        } else {
            y = c & TOP ? r->y0 : r->y1;
            x = lerp(ox0, ox1, (unsigned long)(y > oy0 ? y - oy0 : oy0 - y),
                     (unsigned long)(oy1 > oy0 ? oy1 - oy0 : oy0 - oy1));
        }
        if (c == c0) {
            x0 = x; y0 = y;
            c0 = outcode(x0, y0, r);
        } else {
            x1 = x; y1 = y;
            c1 = outcode(x1, y1, r);
        }
    }
    *ax = (short)x0; *ay = (short)y0;
    *bx = (short)x1; *by = (short)y1;
    return 1;
}
