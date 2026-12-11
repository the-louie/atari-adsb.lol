#include "gfx.h"

#include "rt.h"

/* Everything here avoids 32-bit multiplies: with the Makefile's
 * -fno-expensive-optimizations gcc turns even y * 160 into a __mulsi3
 * call, so addresses use mulu16 and the plane shift. */

/* First word of the 16-pixel group holding (x, y) */
static inline unsigned short *group(const screen_t *s, short x, short y)
{
    return (unsigned short *)(s->base + mulu16((unsigned short)y, (unsigned short)s->line_bytes)) +
           ((x >> 4) << s->plane_shift);
}
#define BIT(x) ((unsigned short)(0x8000u >> ((x) & 15)))

static void plot(unsigned short *w, unsigned short bit, short planes, short color)
{
    short p;
    for (p = 0; p < planes; p++, color >>= 1) {
        if (color & 1) w[p] |= bit;
        else w[p] &= (unsigned short)~bit;
    }
}

void gfx_clear(screen_t *s, short color)
{
    /* One 16-pixel group of every plane, repeated over the screen as longs:
     * 4 planes = 8 bytes, 2 planes = 4 bytes, 1 plane = 2 bytes (doubled). */
    unsigned short g[4];
    unsigned long pat[2], *d = (unsigned long *)s->base;
    short p, i;
    long n;
    for (p = 0; p < 4; p++) g[p] = (color >> (p % s->planes)) & 1 ? 0xffff : 0;
    for (i = 0; i < 2; i++) pat[i] = (unsigned long)g[2 * i] << 16 | g[2 * i + 1];
    if (s->planes < 4) pat[1] = pat[0];
    if (s->planes == 1) pat[0] = pat[1] = g[0] ? 0xffffffffUL : 0;
    for (n = SCREEN_BYTES / 8; n; n--) {
        *d++ = pat[0];
        *d++ = pat[1];
    }
}

void gfx_pixel(screen_t *s, short x, short y, short color)
{
    if (x < 0 || y < 0 || x >= s->width || y >= s->height) return;
    plot(group(s, x, y), BIT(x), s->planes, color);
}

void gfx_hline(screen_t *s, short x0, short x1, short y, short color)
{
    unsigned short *w, lmask, rmask;
    short g0, g1, p;
    if (x0 > x1) { short t = x0; x0 = x1; x1 = t; }
    if (y < 0 || y >= s->height || x1 < 0 || x0 >= s->width) return;
    if (x0 < 0) x0 = 0;
    if (x1 >= s->width) x1 = s->width - 1;
    g0 = x0 >> 4;
    g1 = x1 >> 4;
    lmask = (unsigned short)(0xffffu >> (x0 & 15));
    rmask = (unsigned short)(0xffffu << (15 - (x1 & 15)));
    w = group(s, x0, y);
    if (g0 == g1) {
        plot(w, lmask & rmask, s->planes, color);
        return;
    }
    plot(w, lmask, s->planes, color);
    for (w += s->planes, g0++; g0 < g1; g0++, w += s->planes)
        for (p = 0; p < s->planes; p++) w[p] = (color >> p) & 1 ? 0xffff : 0;
    plot(w, rmask, s->planes, color);
}

void gfx_span(screen_t *s, short x0, short x1, short y, short c1, short c2, unsigned short pat)
{
    unsigned short *w, lmask, rmask, fill[4];
    short g0, g1, p;
    if (x0 > x1) { short t = x0; x0 = x1; x1 = t; }
    if (y < 0 || y >= s->height || x1 < 0 || x0 >= s->width) return;
    if (x0 < 0) x0 = 0;
    if (x1 >= s->width) x1 = s->width - 1;
    /* Each plane's 16 pixels: c1's bit where pat is clear, c2's where set */
    for (p = 0; p < s->planes; p++)
        fill[p] = (unsigned short)(((c1 >> p) & 1 ? ~pat : 0) | ((c2 >> p) & 1 ? pat : 0));
    g0 = x0 >> 4;
    g1 = x1 >> 4;
    lmask = (unsigned short)(0xffffu >> (x0 & 15));
    rmask = (unsigned short)(0xffffu << (15 - (x1 & 15)));
    w = group(s, x0, y);
    if (g0 == g1) lmask &= rmask;
    for (p = 0; p < s->planes; p++) w[p] = (w[p] & (unsigned short)~lmask) | (fill[p] & lmask);
    if (g0 == g1) return;
    for (w += s->planes, g0++; g0 < g1; g0++, w += s->planes)
        for (p = 0; p < s->planes; p++) w[p] = fill[p];
    for (p = 0; p < s->planes; p++) w[p] = (w[p] & (unsigned short)~rmask) | (fill[p] & rmask);
}

#define BOX_EDGE(k, m) w[k] = (w[k] & (unsigned short)~(m)) | (fill[k] & (m))
#define BOX_ROWS(EDGES, MID)                                     \
    for (n = y1 - y0 + 1; n; n--, row += lw) {                   \
        unsigned short *w = row;                                 \
        short g;                                                 \
        EDGES(lmask);                                            \
        if (mid < 0) continue;                                   \
        for (w += planes, g = mid; g; g--, w += planes) { MID; } \
        EDGES(rmask);                                            \
    }
#define EDGES4(m) BOX_EDGE(0, m); BOX_EDGE(1, m); BOX_EDGE(2, m); BOX_EDGE(3, m)
#define EDGES2(m) BOX_EDGE(0, m); BOX_EDGE(1, m)
#define EDGES1(m) BOX_EDGE(0, m)

/* Unrolled per plane count: label boxes, ~20 a frame. */
void gfx_box(screen_t *s, short x0, short y0, short x1, short y1, short color)
{
    unsigned short *row, lmask, rmask, fill[4];
    unsigned long f01, f23;
    short p, n, mid, lw = s->line_bytes >> 1, planes = s->planes;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= s->width) x1 = s->width - 1;
    if (y1 >= s->height) y1 = s->height - 1;
    if (x0 > x1 || y0 > y1) return;
    for (p = 0; p < 4; p++) fill[p] = (color >> p) & 1 ? 0xffff : 0;
    f01 = ((unsigned long)fill[0] << 16) | fill[1];
    f23 = ((unsigned long)fill[2] << 16) | fill[3];
    lmask = (unsigned short)(0xffffu >> (x0 & 15));
    rmask = (unsigned short)(0xffffu << (15 - (x1 & 15)));
    mid = (x1 >> 4) - (x0 >> 4) - 1;   /* whole groups between the ends; -1: one group */
    if (mid < 0) lmask &= rmask;
    row = group(s, x0, y0);
    if (planes == 4) {
        BOX_ROWS(EDGES4, ((unsigned long *)w)[0] = f01; ((unsigned long *)w)[1] = f23)
    } else if (planes == 2) {
        BOX_ROWS(EDGES2, ((unsigned long *)w)[0] = f01)
    } else {
        BOX_ROWS(EDGES1, w[0] = fill[0])
    }
}

/* One Bresenham loop per plane count, with the colour's per-plane set or
 * clear decided outside the loop: the pixel loop does no call, no plane
 * loop and no multiply. */
#define PLANE(k)                                   \
    if (set & (1 << (k))) w[k] |= bit;             \
    else w[k] &= (unsigned short)~bit;

#define LINE_LOOP(PLOT, planes)                                        \
    for (; n; n--) {                                                   \
        short e2 = (short)(err << 1);                                  \
        PLOT                                                           \
        if (e2 > -dy) {                                                \
            err -= dy;                                                 \
            if (right) {                                               \
                if (!(bit >>= 1)) { bit = 0x8000; w += (planes); }     \
            } else {                                                   \
                if (!(bit <<= 1)) { bit = 1; w -= (planes); }          \
            }                                                          \
        }                                                              \
        if (e2 < dx) {                                                 \
            err += dx;                                                 \
            w += sy;                                                   \
        }                                                              \
    }

#define OR_PLANE(k) \
    if (set & (1 << (k))) w[k] |= bit;

static void line(screen_t *s, short x0, short y0, short x1, short y1, short color, int or_only)
{
    short dx, dy, err, n, right, sy, set = color;
    unsigned short *w, bit;

    if (x0 < 0 || x1 < 0 || y0 < 0 || y1 < 0 || x0 >= s->width || x1 >= s->width ||
        y0 >= s->height || y1 >= s->height)
        return;
    dx = x1 > x0 ? x1 - x0 : x0 - x1;
    dy = y1 > y0 ? y1 - y0 : y0 - y1;
    right = x1 > x0;
    sy = y1 > y0 ? s->line_bytes / 2 : -(s->line_bytes / 2);
    err = dx - dy;
    w = group(s, x0, y0);
    bit = BIT(x0);
    n = (dx > dy ? dx : dy) + 1;

    if (or_only) {
        /* Advance to the single plane when the colour has just one bit
         * (the usual case): one read-modify-write per pixel. */
        short planes = s->planes;
        if (set == 1 || set == 2 || set == 4 || set == 8) {
            short k = set == 1 ? 0 : set == 2 ? 1 : set == 4 ? 2 : 3;
            if (k >= planes) return;
            w += k;
            set = 1;
            switch (planes) {
            case 4: LINE_LOOP(OR_PLANE(0), 4) return;
            case 2: LINE_LOOP(OR_PLANE(0), 2) return;
            default: LINE_LOOP(OR_PLANE(0), 1) return;
            }
        }
        switch (planes) {
        case 4: LINE_LOOP(OR_PLANE(0) OR_PLANE(1) OR_PLANE(2) OR_PLANE(3), 4) return;
        case 2: LINE_LOOP(OR_PLANE(0) OR_PLANE(1), 2) return;
        default: LINE_LOOP(OR_PLANE(0), 1) return;
        }
    }
    switch (s->planes) {
    case 4: LINE_LOOP(PLANE(0) PLANE(1) PLANE(2) PLANE(3), 4) break;
    case 2: LINE_LOOP(PLANE(0) PLANE(1), 2) break;
    default: LINE_LOOP(PLANE(0), 1) break;
    }
}

void gfx_line(screen_t *s, short x0, short y0, short x1, short y1, short color)
{
    line(s, x0, y0, x1, y1, color, 0);
}

void gfx_line_or(screen_t *s, short x0, short y0, short x1, short y1, short color)
{
    line(s, x0, y0, x1, y1, color, 1);
}

void gfx_copy(unsigned char *dst, const unsigned char *src)
{
    /* 40 bytes (10 registers) per movem pair, 800 times = 32000 bytes */
    short n = 800;
    __asm__ volatile(
        "1:\tmovem.l (%0)+,%%d0-%%d6/%%a2-%%a4\n\t"
        "movem.l %%d0-%%d6/%%a2-%%a4,(%1)\n\t"
        "lea 40(%1),%1\n\t"
        "subq.w #1,%2\n\t"
        "bne.s 1b"
        : "+a"(src), "+a"(dst), "+d"(n)
        :
        : "d0", "d1", "d2", "d3", "d4", "d5", "d6", "a2", "a3", "a4", "cc", "memory");
}
