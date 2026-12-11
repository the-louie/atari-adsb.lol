#include "mapview.h"

#include "gfx.h"
#include "rt.h"
#include "text.h"

static short clamp16(long v) { return (short)(v < -32768 ? -32768 : v > 32767 ? 32767 : v); }

void mv_init(mapview_t *v, const screen_t *s, short ax, short ay, short aw, short ah,
             short cx, short cy, unsigned short range_dam)
{
    long half_w, half_h;
    v->ax = ax;
    v->ay = ay;
    v->aw = aw;
    v->ah = ah;
    v->px = ax + aw / 2;
    v->py = ay + ah / 2;
    v->cx = cx;
    v->cy = cy;
    if (range_dam < MV_MIN_RANGE(ah)) range_dam = MV_MIN_RANGE(ah);
    v->ky = (short)(((long)(ah / 2) << 16) / range_dam);
    if (v->ky < 1) v->ky = 1;
    v->kx = (short)(v->ky * s->aspect_y / s->aspect_x);

    /* Decametres from the centre to each edge; at most 32767 so a clipped
     * point's offset from the centre fits the 16-bit multiply in mv_x. */
    half_w = ((long)(v->px - ax) << 16) / v->kx;
    half_h = ((long)(v->py - ay) << 16) / v->ky;
    if (half_w > 32767) half_w = 32767;
    if (half_h > 32767) half_h = 32767;
    v->clip.x0 = clamp16((long)cx - half_w);
    v->clip.x1 = clamp16((long)cx + half_w);
    v->clip.y0 = clamp16((long)cy - half_h);
    v->clip.y1 = clamp16((long)cy + half_h);
}

void mv_unproject(const mapview_t *v, short px, short py, short *x, short *y)
{
    long dx = ((long)(px - v->px) << 16) / v->kx, dy = ((long)(v->py - py) << 16) / v->ky;
    *x = clamp16(v->cx + dx);
    *y = clamp16(v->cy + dy);
}

int mv_airport_at(const mapview_t *v, const map_t *m, short px, short py, short *x, short *y)
{
    return mv_airport_named(v, m, px, py, x, y, 0);
}

int mv_airport_named(const mapview_t *v, const map_t *m, short px, short py, short *x, short *y, char *name)
{
    unsigned short i, k;
    short best = 6 * 6 * 2;
    int found = 0;
    for (i = 0; i < m->nsect; i++) {
        const map_sect_t *sc = &m->sect[i];
        const unsigned char *q = sc->data;
        if (sc->kind != MS_POINTS) continue;
        for (k = 0; k < sc->count; k++, q += 6 + q[1] + (q[1] & 1)) {
            short ax = ((const short *)q)[1], ay = ((const short *)q)[2], dx, dy, d;
            if (q[0] != 1) continue;
            if (ax < v->clip.x0 || ax > v->clip.x1 || ay < v->clip.y0 || ay > v->clip.y1) continue;
            dx = mv_x(v, ax) - px;
            dy = mv_y(v, ay) - py;
            if (dx < -5 || dx > 5 || dy < -5 || dy > 5) continue;
            d = muls16(dx, dx) + muls16(dy, dy);
            if (d < best) {
                best = d;
                *x = ax;
                *y = ay;
                found = 1;
                if (name) {
                    memcpy(name, q + 6, q[1] < 31 ? q[1] : 31);
                    name[q[1] < 31 ? q[1] : 31] = 0;
                }
            }
        }
    }
    return found;
}

static const short *polyline(const mapview_t *v, screen_t *s, const short *p, short color, int set);

void mv_polyline(const mapview_t *v, screen_t *s, const short *pts, short color)
{
    polyline(v, s, pts, color, 1);
}

/* Keep a projected point inside the area: rounding at the clip edge can
 * land one pixel outside it. */
static short in(short v, short lo, short hi) { return v < lo ? lo : v > hi ? hi : v; }

/* One point list (u16 n, n x (x, y)) as connected lines; returns the
 * position after it. OR-drawn: the map goes onto a cleared layer. Each
 * point is projected once (a segment reuses its start from the one
 * before unless clipping moved it), and segments that start and end on
 * the same pixel are skipped: an overview has several points per pixel. */
/* OR one pixel in: a one-step segment is its two end pixels, the same as
 * gfx_line_or draws, without its set-up */
static void or_pixel(const screen_t *s, short x, short y, short color)
{
    unsigned short *w = (unsigned short *)(s->base + mulu16((unsigned short)y, (unsigned short)s->line_bytes)) +
                        ((x >> 4) << s->plane_shift);
    unsigned short bit = (unsigned short)(0x8000u >> (x & 15));
    short p;
    for (p = 0; color; p++, color >>= 1)
        if (color & 1) w[p] |= bit;
}

static const short *polyline(const mapview_t *v, screen_t *s, const short *p, short color, int set)
{
    unsigned short n = (unsigned short)*p++;
    short x0 = v->ax, x1 = v->ax + v->aw - 1, y0 = v->ay, y1 = v->ay + v->ah - 1;
    short px = 0, py = 0, have = 0;
    const cliprect *c = &v->clip;
    for (; n > 1; n--, p += 2) {
        short ax = p[0], ay = p[1], bx = p[2], by = p[3], sx, sy, ex, ey;
        /* Wholly inside, as most are: no clipping to do */
        if ((ax < c->x0 || ax > c->x1 || ay < c->y0 || ay > c->y1 || bx < c->x0 || bx > c->x1 ||
             by < c->y0 || by > c->y1) &&
            !clip_line(&ax, &ay, &bx, &by, c)) {
            have = 0;
            continue;
        }
        if (have && ax == p[0] && ay == p[1]) {
            sx = px;
            sy = py;
        } else {
            sx = in(mv_x(v, ax), x0, x1);
            sy = in(mv_y(v, ay), y0, y1);
        }
        ex = in(mv_x(v, bx), x0, x1);
        ey = in(mv_y(v, by), y0, y1);
        if (sx != ex || sy != ey || !have) {
            short dx = ex - sx, dy = ey - sy;
            if (dx >= -1 && dx <= 1 && dy >= -1 && dy <= 1) {
                if (set) {
                    gfx_pixel(s, sx, sy, color);
                    gfx_pixel(s, ex, ey, color);
                } else {
                    or_pixel(s, sx, sy, color);
                    or_pixel(s, ex, ey, color);
                }
            } else {
                if (set) gfx_line(s, sx, sy, ex, ey, color);
                else gfx_line_or(s, sx, sy, ex, ey, color);
            }
        }
        px = ex;
        py = ey;
        have = bx == p[2] && by == p[3];
    }
    return n ? p + 2 : p;   /* past the last point */
}

static int box_visible(const cliprect *c, const short *b)
{
    return b[0] <= c->x1 && b[2] >= c->x0 && b[1] <= c->y1 && b[3] >= c->y0;
}

/* Even-odd scanline fill of one polygon (its rings from p) in pixels.
 * Rules, mirrored by tools/fillref.py: vertices are projected like mv_x/
 * mv_y (without the 16-bit wrap); an edge covers rows top <= y < bottom;
 * its x steps in 16.16 from x_top + 0.5 by (dx << 16) / dy (truncated);
 * a row's crossings, sorted, pair up into spans [xa, xb). */
#define FILL_EDGES 512
typedef struct {
    short top, bot;
    long x, dx;   /* 16.16 */
} edge_t;
static edge_t edges[FILL_EDGES];
static short order[FILL_EDGES], active[FILL_EDGES], first_row[402];
#define XS_MAX 128   /* crossings kept a row (tools/fillref.py alike) */

/* Offsets that fit 16 bits take one muls.w; wider ones (points far off a
 * zoomed-in view) the long multiply. Same results either way. */
static long scale(long d, short k)
{
    return (d >= -32768 && d <= 32767 ? muls16((short)d, k) : d * k) + 0x8000L;
}
static long proj_x(const mapview_t *v, short x) { return v->px + (scale((long)x - v->cx, v->kx) >> 16); }
static long proj_y(const mapview_t *v, short y) { return v->py - (scale((long)y - v->cy, v->ky) >> 16); }

/* (a << 16) / b truncated, for 0 <= a < 32768 * b and 0 < b < 32768, from
 * two divu.w (integer part, then the fraction from the remainder) instead
 * of a __udivsi3 call */
static unsigned long slope(unsigned long a, unsigned short b)
{
    unsigned long q = a, f;
    __asm__("divu.w %1,%0" : "+d"(q) : "d"(b) : "cc");   /* low: a / b, high: a % b */
    f = q & 0xffff0000UL;                              /* remainder << 16 */
    __asm__("divu.w %1,%0" : "+d"(f) : "d"(b) : "cc");
    return (q << 16) | (f & 0xffff);
}

/* A fill's plane words for each of the 4 pattern rows: c1 where the
 * pattern is clear, c2 where set (gfx_span's rule) */
typedef struct {
    unsigned short w[4][4];   /* [y & 3][plane] */
} fillpen;

static void fill_pen(fillpen *f, const screen_t *s, short c1, short c2, const unsigned short *pat)
{
    short r, p;
    for (r = 0; r < 4; r++) {
        unsigned short pt = pat ? pat[r] : 0;
        for (p = 0; p < s->planes; p++)
            f->w[r][p] = (unsigned short)(((c1 >> p) & 1 ? ~pt : 0) | ((c2 >> p) & 1 ? pt : 0));
    }
}

/* gfx_span's pixels for [xa, xb] (inside the screen) on the row at `row`,
 * without its per-call set-up: the fill's spans are most of a view's time */
static const unsigned short lmasks[16] = {
    0xffff, 0x7fff, 0x3fff, 0x1fff, 0x0fff, 0x07ff, 0x03ff, 0x01ff,
    0x00ff, 0x007f, 0x003f, 0x001f, 0x000f, 0x0007, 0x0003, 0x0001,
};
#define EDGE(k, m) w[k] = (w[k] & (unsigned short)~(m)) | (f[k] & (m))

static void span(const screen_t *s, unsigned short *row, short xa, short xb, const unsigned short *f)
{
    short g0 = xa >> 4, n = (xb >> 4) - g0 - 1, planes = s->planes;
    unsigned short lm = lmasks[xa & 15], rm = (unsigned short)~lmasks[xb & 15] | (0x8000u >> (xb & 15));
    unsigned short *w = row + (g0 << s->plane_shift);
    if (n < 0) lm &= rm;
    if (planes == 4) {
        EDGE(0, lm); EDGE(1, lm); EDGE(2, lm); EDGE(3, lm);
        if (n < 0) return;
        w += 4;
        if (n) {
            unsigned long a = ((unsigned long)f[0] << 16) | f[1], b = ((unsigned long)f[2] << 16) | f[3];
            unsigned long *l = (unsigned long *)w;
            do { *l++ = a; *l++ = b; } while (--n);
            w = (unsigned short *)l;
        }
        EDGE(0, rm); EDGE(1, rm); EDGE(2, rm); EDGE(3, rm);
    } else if (planes == 2) {
        EDGE(0, lm); EDGE(1, lm);
        if (n < 0) return;
        w += 2;
        if (n) {
            unsigned long a = ((unsigned long)f[0] << 16) | f[1], *l = (unsigned long *)w;
            do *l++ = a; while (--n);
            w = (unsigned short *)l;
        }
        EDGE(0, rm); EDGE(1, rm);
    } else {
        EDGE(0, lm);
        if (n < 0) return;
        w++;
        for (; n; n--) *w++ = f[0];
        EDGE(0, rm);
    }
}

static const short *fill_poly(const mapview_t *v, screen_t *s, const short *p, const fillpen *fp)
{
    unsigned short rings = (unsigned short)p[0], r, n, i;
    short ne = 0, ymin = 32767, ymax = -32768, y, k, big, nact = 0, next = 0, nord = 0;
    short ay = v->ay, by = v->ay + v->ah, ax = v->ax, bx = v->ax + v->aw - 1;
    p += 5;
    for (r = 0; r < rings; r++) {
        long lx, ly;
        n = (unsigned short)*p++;
        lx = proj_x(v, p[2 * (n - 1)]);
        ly = proj_y(v, p[2 * (n - 1) + 1]);
        for (i = 0; i < n; i++, p += 2) {
            long cx = proj_x(v, p[0]), cy = proj_y(v, p[1]);
            /* Edges wholly above or below the view never reach a row drawn */
            if (cy != ly && ne < FILL_EDGES && (cy > ay || ly > ay) && (cy < by || ly < by)) {
                edge_t *e = &edges[ne++];
                long tx = cy < ly ? cx : lx, bxx = cy < ly ? lx : cx;
                long ty = cy < ly ? cy : ly, byy = cy < ly ? ly : cy;
                long ddx = bxx - tx, ddy = byy - ty;
                e->top = (short)(ty < -16000 ? -16000 : ty > 16000 ? 16000 : ty);
                e->bot = (short)(byy < -16000 ? -16000 : byy > 16000 ? 16000 : byy);
                if ((tx < ax && bxx < ax) || (tx > bx && bxx > bx)) {
                    /* Wholly left or right of the view: its crossings only
                     * count for parity and are clamped to the view's edge,
                     * so a vertical edge just outside does the same, with
                     * no division and nothing to step */
                    e->dx = 0;
                    e->x = (long)(tx < ax ? ax - 1 : bx + 1) << 16;
                } else {
                    unsigned long adx = (unsigned long)(ddx < 0 ? -ddx : ddx);
                    unsigned long sl = ddy < 32768 && adx < 32768UL * (unsigned long)ddy
                                           ? slope(adx, (unsigned short)ddy)
                                           : (adx << 16) / (unsigned long)ddy;
                    e->dx = ddx < 0 ? -(long)sl : (long)sl;
                    e->x = (tx << 16) + 0x8000L;
                    if (e->top != ty) e->x += (e->top - ty) * e->dx;   /* clamped: rare */
                }
                if (e->top < ymin) ymin = e->top;
                if (e->bot > ymax) ymax = e->bot;
            }
            lx = cx;
            ly = cy;
        }
    }
    if (ymin < ay) ymin = ay;
    if (ymax > by) ymax = by;
    if (ymin >= ymax) return p;
    /* Edges that start above the view: move them to its first row once
     * (x + rows * dx, the same integers as stepping row by row) */
    for (k = 0; k < ne; k++)
        if (edges[k].top < ymin && edges[k].bot > ymin) {
            edges[k].x += (long)(ymin - edges[k].top) * edges[k].dx;
            edges[k].top = ymin;
        }
    /* Big polygons (the overview's 400 km tiles have hundreds of edges):
     * edges in order of their first row (a counting sort) and an active
     * list, so each row steps only the edges crossing it. Small ones are
     * faster with the plain loop. The crossings, and so the pixels, are
     * the same either way (up to XS_MAX a row). */
    big = ne > 48;
    if (big) {
        for (y = 0; y <= ymax - ymin; y++) first_row[y] = 0;
        for (k = 0; k < ne; k++)
            if (edges[k].bot > ymin && edges[k].top < ymax) first_row[edges[k].top - ymin + 1]++;
        for (y = 1; y <= ymax - ymin; y++) first_row[y] += first_row[y - 1];
        for (k = 0; k < ne; k++)
            if (edges[k].bot > ymin && edges[k].top < ymax) order[first_row[edges[k].top - ymin]++] = k;
        nord = first_row[ymax - ymin - 1];
        nact = next = 0;
    }
    for (y = ymin; y < ymax; y++) {
        short xs[XS_MAX], nx = 0, a;
        if (big) {
            while (next < nord && edges[order[next]].top == y) active[nact++] = order[next++];
            for (k = 0; k < nact;) {
                edge_t *e = &edges[active[k]];
                short x;
                if (y >= e->bot) {
                    active[k] = active[--nact];
                    continue;
                }
                x = (short)(e->x >> 16);
                e->x += e->dx;
                if (nx < XS_MAX) {
                    for (a = nx++; a > 0 && xs[a - 1] > x; a--) xs[a] = xs[a - 1];
                    xs[a] = x;
                }
                k++;
            }
        } else
        for (k = 0; k < ne; k++) {
            edge_t *e = &edges[k];
            if (y >= e->top && y < e->bot) {
                short x = (short)(e->x >> 16);
                e->x += e->dx;
                if (nx < XS_MAX) {   /* insertion sort as we go */
                    for (a = nx++; a > 0 && xs[a - 1] > x; a--) xs[a] = xs[a - 1];
                    xs[a] = x;
                }
            }
        }
        if (nx >= 2) {
            unsigned short *row = (unsigned short *)(s->base + mulu16((unsigned short)y,
                                                                     (unsigned short)s->line_bytes));
            const unsigned short *f = fp->w[y & 3];
            for (a = 0; a + 1 < nx; a += 2) {
                short xa = xs[a], xb = xs[a + 1] - 1;
                if (xa < ax) xa = ax;
                if (xb > bx) xb = bx;
                if (xa <= xb) span(s, row, xa, xb, f);
            }
        }
    }
    return p;
}

/* v2: filled land (with an optional 4-row pattern in c2) and lakes, then
 * shores at the given level and borders; polygons and runs whose bounding
 * box is off screen are skipped whole. */
static short level_for(const mapview_t *v, const map_t *m)
{
    long top_km = (long)(v->clip.y1 - v->cy) * m->unit_m / 1000;
    return top_km > MV_DETAIL_KM ? ML_OVERVIEW : top_km > MV_NEAR_KM ? ML_MID : ML_NEAR;
}

short mv_level(const mapview_t *v, const map_t *m) { return level_for(v, m); }

/* A section at level sl is drawn in a view at level (overview, mid, near) */
static int level_ok(unsigned char sl, short level)
{
    return sl == ML_EVERY || sl == level || (sl == ML_DETAIL && level != ML_OVERVIEW);
}

void mv_fill_map(const mapview_t *v, screen_t *s, const map_t *m, short land, short land2,
                 const unsigned short *pat, short lake)
{
    unsigned short i, k;
    short level = level_for(v, m);
    fillpen pland, plake;
    fill_pen(&pland, s, land, land2, pat);
    fill_pen(&plake, s, lake, lake, 0);
    for (i = 0; i < m->nsect; i++) {
        const map_sect_t *st = &m->sect[i];
        const short *p = (const short *)st->data;
        if (st->kind != MS_LAND && st->kind != MS_LAKE) continue;
        if (!level_ok(st->level, level)) continue;
        for (k = 0; k < st->count; k++) {
            if (box_visible(&v->clip, p + 1)) {
                p = fill_poly(v, s, p, st->kind == MS_LAND ? &pland : &plake);
            } else {
                unsigned short r, rings = (unsigned short)p[0];
                p += 5;
                for (r = 0; r < rings; r++) p += 1 + 2 * (unsigned short)*p;
            }
        }
    }
}

/* v2 outlines: shores (coastlines) at the given level and borders, each
 * run skipped whole when its bounding box is off screen. */
/* borders_only: no shores, and the borders set in color rather than ORed */
static void draw_v2(const mapview_t *v, screen_t *s, const map_t *m, short level, short color,
                    int borders_only)
{
    unsigned short i, k;
    for (i = 0; i < m->nsect; i++) {
        const map_sect_t *st = &m->sect[i];
        const short *p = (const short *)st->data;
        if (!level_ok(st->level, level)) continue;
        if (st->kind != MS_BORDER && (st->kind != MS_COAST || borders_only)) continue;
        for (k = 0; k < st->count; k++) {
            if (box_visible(&v->clip, p)) p = polyline(v, s, p + 4, color, borders_only);
            else p += 5 + 2 * (unsigned short)p[4];
        }
    }
}

/* Draws with gfx_line_or: the map goes onto a cleared layer (colour 0),
 * where OR-only drawing is exact and much faster. v2 maps are drawn at
 * the overview level when the view shows more than MV_DETAIL_KM from the
 * centre to its top, else at the detail level (and mid or near by
 * MV_NEAR_KM). */
void mv_draw_map(const mapview_t *v, screen_t *s, const map_t *m, short color)
{
    const short *p = m->data;
    unsigned short i;

    if (m->version == 2) {
        draw_v2(v, s, m, level_for(v, m), color, 0);
        return;
    }
    for (i = 0; i < m->count; i++) p = polyline(v, s, p, color, 0);
}

void mv_style(const screen_t *s, mapstyle_t *st)
{
    static const unsigned short speckle[4] = {0x8810, 0x0000, 0x2204, 0x0000};
    static const unsigned short dither[4] = {0xaaaa, 0x5555, 0xaaaa, 0x5555};
    const unsigned short *pat = s->rez == REZ_HIGH ? dither : speckle;
    short i;
    st->sea = screen_pen(C_BG);
    st->land = screen_pen(C_LAND);
    st->land2 = screen_pen(C_LAND2);
    st->lake = screen_pen(C_LAKE);
    st->shore = screen_pen(C_COAST);
    st->marker = screen_pen(C_LABEL);
    /* Whole-country airports: red, or white in ST Medium, whose fourth
     * colour is the aircraft's magenta */
    st->alert = screen_pen(s->rez == REZ_MED ? C_LABEL : C_ALERT);
    st->shores = 1;
    st->border = screen_pen(C_GROUND);
    st->has_pat = st->land2 != st->land;
    for (i = 0; i < 4; i++) st->pat[i] = pat[i];
}

/* Airports: a red 3x3 square, with the IATA code when zoomed in; cities
 * (detail views only): a 2x2 dot and the name. Text, in the small font, is ORed into the label
 * colour. */
static void markers(const mapview_t *v, screen_t *s, const map_t *m, const mapstyle_t *st,
                    int cities)
{
    unsigned short i, k;
    short th;
    text_small(1);
    th = text_height();
    for (i = 0; i < m->nsect; i++) {
        const map_sect_t *sc = &m->sect[i];
        const unsigned char *q = sc->data;
        if (sc->kind != MS_POINTS) continue;
        for (k = 0; k < sc->count; k++) {
            unsigned char type = q[0], n = q[1];
            short x = ((const short *)q)[1], y = ((const short *)q)[2];
            char name[32];
            short px, py, j, city = type == 2;
            memcpy(name, q + 6, n);
            name[n] = 0;
            q += 6 + n + (n & 1);
            if (city && !cities) continue;
            if (x < v->clip.x0 || x > v->clip.x1 || y < v->clip.y0 || y > v->clip.y1) continue;
            px = mv_x(v, x);
            py = mv_y(v, y);
            if (type == 3) {   /* a region's label (WORLD.MAP): the name alone, centred */
                text_draw(s, px - text_width(name) / 2, py - th / 2, name, st->marker, TEXT_OR);
                continue;
            }
            for (j = city ? 0 : -1; j <= 1; j++)
                if (py + j >= v->ay && py + j < v->ay + v->ah)
                    gfx_span(s, px - (city ? 0 : 1), px + 1, py + j, city ? st->marker : st->alert,
                             city ? st->marker : st->alert, 0);   /* airports red at every zoom */
            if (!city)   /* airports: the IATA code, up to the space before the name */
                for (j = 0; name[j]; j++)
                    if (name[j] == ' ') name[j] = 0;
            if (cities) text_draw(s, px + 4, py - th / 2, name, st->marker, TEXT_OR);
        }
    }
    text_small(0);
}

/* The picture section drawn for exactly this view and screen, or 0 */
static const map_sect_t *picture_for(const mapview_t *v, const screen_t *s, const map_t *m)
{
    unsigned short i;
    if ((v->ax & 15) || v->ay || v->cx || v->cy) return 0;
    for (i = 0; i < m->nsect; i++) {
        const map_sect_t *sc = &m->sect[i];
        const short *h = (const short *)sc->data;
        if (sc->kind == MS_PICTURE && h[0] == s->rez && h[1] == v->aw && h[2] == v->ah &&
            h[3] == v->kx && h[4] == v->ky)
            return sc;
    }
    return 0;
}

/* The picture into its area (the view's, x a multiple of 16): rows of
 * 16-pixel groups as screen memory holds them, run-length packed as one
 * sequence: control word n >= 0 then n+1 groups as they are, n < 0 then
 * one group repeated 1-n times (utils/maps/mapv2.py pack_groups). Stops at the
 * end of the data or of the area. */
static void unpack(const map_sect_t *sc, const mapview_t *v, screen_t *s)
{
    const short *q = (const short *)(sc->data + 10), *end = (const short *)(sc->data + sc->len);
    short planes = s->planes, per_row = v->aw >> 4, left_in_row = per_row, rows = v->ah;
    unsigned char *row = s->base + mulu16((unsigned short)v->ay, (unsigned short)s->line_bytes) +
                         ((v->ax >> 4) << (s->plane_shift + 1));
    unsigned short *d = (unsigned short *)row;
    while (rows > 0 && q < end) {
        short n = *q++, k = n >= 0 ? n + 1 : 1 - n, lit = n >= 0;
        if (end - q < (lit ? (long)k * planes : planes)) return;
        for (; k; k--) {
            const unsigned short *g = (const unsigned short *)q;
            if (planes == 4) {
                ((unsigned long *)d)[0] = ((const unsigned long *)g)[0];
                ((unsigned long *)d)[1] = ((const unsigned long *)g)[1];
            } else if (planes == 2) {
                *(unsigned long *)d = *(const unsigned long *)g;
            } else {
                *d = *g;
            }
            d += planes;
            if (lit) q += planes;
            if (!--left_in_row) {
                if (!--rows) return;
                row += s->line_bytes;
                d = (unsigned short *)row;
                left_in_row = per_row;
            }
        }
        if (!lit) q += planes;
    }
}

void mv_render(const mapview_t *v, screen_t *s, const map_t *m, const mapstyle_t *st)
{
    gfx_clear(s, st->sea);
    if (m->version == 2) {
        short detail = level_for(v, m) != ML_OVERVIEW;
        const map_sect_t *pic = picture_for(v, s, m);
        if (pic) {
            unpack(pic, v, s);   /* the same pixels, drawn on the host */
        } else {
            mv_fill_map(v, s, m, st->land, st->land2, st->has_pat ? st->pat : 0, st->lake);
            if (st->shores) mv_draw_map(v, s, m, st->shore);
            else draw_v2(v, s, m, level_for(v, m), st->border, 1);   /* the fill's edge is the coast */
        }
        markers(v, s, m, st, detail);
    } else {
        mv_draw_map(v, s, m, st->shore);
    }
}
