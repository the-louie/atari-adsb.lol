#include "acdraw.h"

#include "gfx.h"
#include "rt.h"
#include "symbols.h"
#include "text.h"

void ac_alt_label(const aircraft_t *a, char *buf)
{
    long ft = (long)a->alt * 25;
    if (a->flags & AF_GROUND) {
        memcpy(buf, "GND", 4);
    } else if (ft >= 10000) {
        buf[0] = 'F';
        buf[1] = 'L';
        fmt_uint(buf + 2, (unsigned long)(ft + 50) / 100, 3);
    } else {
        fmt_uint(buf, ft < 0 ? 0 : (unsigned long)(ft + 50) / 100 * 100, 1);
    }
}

static int inside(const cliprect *r, short x, short y)
{
    return x >= r->x0 && x <= r->x1 && y >= r->y0 && y <= r->y1;
}

/* Symbol and label must fit wholly on screen, so gfx_line never skips a
 * wing and labels are never half-drawn at the map edge. */
#define MARGIN 7

/* Boxes already taken this frame: labels placed and symbols drawn */
typedef struct {
    short x0, y0, x1, y1;
} box;
static box taken[2 * TRAFFIC_MAX];
static short ntaken;
/* The hovered aircraft's label as last placed: part of its target */
static box hover_box;
static const aircraft_t *hover_owner;

static int free_at(const box *b)
{
    short i;
    for (i = 0; i < ntaken; i++)
        if (b->x0 <= taken[i].x1 && b->x1 >= taken[i].x0 && b->y0 <= taken[i].y1 && b->y1 >= taken[i].y0)
            return 0;
    return 1;
}

/* Right of the symbol, left, above, below: the first spot inside the map
 * area that overlaps nothing placed so far (with force, failing that the
 * first inside the area: the hovered label always shows). 0 if there is
 * none. (lx, ly)
 * is the text; its box has a 1-pixel border around the w x h text. */
static int place(const mapview_t *v, short px, short py, short w, short h, short *lx, short *ly,
                 int force)
{
    short k, pass;
    for (pass = 0; pass < (force ? 2 : 1); pass++)   /* force: the first spot on the map at all */
    for (k = 0; k < 4; k++) {
        box b;
        short x = k == 0 ? px + 8 : k == 1 ? px - 8 - w : px - w / 2;
        short y = k < 2 ? py - h / 2 : k == 2 ? py - 8 - h : py + 8;
        x &= ~7;   /* byte-aligned: text.c's fast path for 8-wide fonts */
        b.x0 = x - 1;
        b.y0 = y - 1;
        b.x1 = x + w;
        b.y1 = y + h;
        if (b.x0 < v->ax || b.y0 < v->ay || b.x1 >= v->ax + v->aw || b.y1 >= v->ay + v->ah) continue;
        if (!pass && !free_at(&b)) continue;
        taken[ntaken++] = b;
        *lx = x;
        *ly = y;
        return 1;
    }
    return 0;
}

/* Screen position of an aircraft that is drawn, or 0 if it is not */
static int where(const aircraft_t *a, const mapview_t *v, short *px, short *py)
{
    if (!a->icao || !inside(&v->clip, a->x, a->y)) return 0;
    *px = mv_x(v, a->x);
    *py = mv_y(v, a->y);
    return *px >= v->ax + MARGIN && *px < v->ax + v->aw - MARGIN && *py >= v->ay + MARGIN &&
           *py < v->ay + v->ah - MARGIN;
}

void ac_airport_label(const mapview_t *v, screen_t *s, short px, short py, const char *name)
{
    char code[8];
    const char *rest = name;
    short n = 0, lh, w, lx, ly, lc = screen_pen(C_LABEL), bc = screen_pen(C_BOX);
    while (*rest && *rest != ' ' && n < 7) code[n++] = *rest++;
    code[n] = 0;
    while (*rest == ' ') rest++;
    text_small(1);
    lh = text_height();
    w = text_width(code);
    if (text_width(rest) > w) w = text_width(rest);
    if (place(v, px, py, w, *rest ? 2 * lh : lh, &lx, &ly, 1)) {
        gfx_box(s, lx - 1, ly - 1, lx + w, ly + (*rest ? 2 * lh : lh), bc);
        text_draw(s, lx, ly, code, lc, TEXT_OR);
        if (*rest) text_draw(s, lx, ly + lh, rest, lc, TEXT_OR);
    }
    text_small(0);
}

int ac_hover_box(short *x0, short *y0, short *x1, short *y1)
{
    if (!hover_owner) return 0;
    *x0 = hover_box.x0;
    *y0 = hover_box.y0;
    *x1 = hover_box.x1;
    *y1 = hover_box.y1;
    return 1;
}

const aircraft_t *ac_at(const traffic_t *t, const mapview_t *v, short x, short y)
{
    const aircraft_t *best = 0;
    short i, px, py, bd = 3 * 3, x0, y0, x1, y1;
    /* On the label shown for the hovered aircraft: that aircraft (the
     * label's box is the one the collision code placed) */
    if (hover_owner && hover_owner->icao && x >= hover_box.x0 && x <= hover_box.x1 && y >= hover_box.y0 &&
        y <= hover_box.y1)
        return hover_owner;
    /* A box in map units a pixel wider than the 5x5 square: most aircraft
     * are ruled out by four compares instead of two multiplies */
    mv_unproject(v, x - 3, y + 3, &x0, &y0);
    mv_unproject(v, x + 3, y - 3, &x1, &y1);
    for (i = 0; i < TRAFFIC_MAX; i++) {
        const aircraft_t *a = &t->ac[i];
        short dx, dy;
        if (!a->icao || a->x < x0 || a->x > x1 || a->y < y0 || a->y > y1) continue;
        if (!where(a, v, &px, &py)) continue;
        dx = px - x;
        dy = py - y;
        if (dx < -2 || dx > 2 || dy < -2 || dy > 2) continue;
        if (dx * dx + dy * dy < bd) {
            bd = dx * dx + dy * dy;
            best = a;
        }
    }
    return best;
}

/* Two passes: every symbol first, reserving its box, then the labels, so
 * no label covers a symbol and none overlaps another. */
void ac_path_add(ac_path *p, short x, short y)
{
    if (p->n && p->xy[2 * p->n - 2] == x && p->xy[2 * p->n - 1] == y) return;
    if (p->n == AC_PATH_MAX) {   /* full: the oldest goes */
        memmove(p->xy, p->xy + 2, (AC_PATH_MAX - 1) * 2 * sizeof p->xy[0]);
        p->n--;
    }
    p->xy[2 * p->n] = x;
    p->xy[2 * p->n + 1] = y;
    p->n++;
}

void ac_path_start(ac_path *p, const aircraft_t *a)
{
    short k;
    p->n = 0;
    for (k = a->trail_n - 1; k >= 0; k--) ac_path_add(p, TRAIL_X(a, k), TRAIL_Y(a, k));
    ac_path_add(p, a->x, a->y);
}

/* One pixel inside the map area (callers have clipped): gfx_pixel's
 * result without its checks and plane loop; trail dots are most of a
 * whole-country frame */
static void plot(const screen_t *s, short x, short y, short c)
{
    unsigned short *w = (unsigned short *)(s->base + mulu16((unsigned short)y, (unsigned short)s->line_bytes)) +
                        ((x >> 4) << s->plane_shift);
    unsigned short bit = (unsigned short)(0x8000u >> (x & 15)), keep = (unsigned short)~bit;
    switch (s->planes) {
    case 4:
        w[3] = c & 8 ? w[3] | bit : w[3] & keep;
        w[2] = c & 4 ? w[2] | bit : w[2] & keep;
        /* fall through */
    case 2:
        w[1] = c & 2 ? w[1] | bit : w[1] & keep;
        /* fall through */
    default:
        w[0] = c & 1 ? w[0] | bit : w[0] & keep;
    }
}

/* A two-point line through mv_polyline (the map's clipping) */
static void line2(const mapview_t *v, screen_t *s, short ax, short ay, short bx, short by, short c)
{
    short pts[5];
    pts[0] = 2;
    pts[1] = ax;
    pts[2] = ay;
    pts[3] = bx;
    pts[4] = by;
    mv_polyline(v, s, pts, c);
}

short ac_draw_all(const traffic_t *t, const mapview_t *v, screen_t *s, int labels, int dots,
                  const aircraft_t *hover, const aircraft_t *sel, const ac_path *path,
                  const ac_route *route, unsigned long now)
{
    short i, k, px, py, drawn = 0;
    /* Trail dots: the last minute in the aircraft colour, older in grey */
    short recent = screen_pen(C_AIRCRAFT), older = screen_pen(C_GROUND);
    unsigned short sec = (unsigned short)(now / 200);
    short aspect = s->aspect_y == 2 ? 1 : 0;
    short lh, lc = screen_pen(C_LABEL), bc = screen_pen(C_BOX);

    ntaken = 0;
    hover_owner = 0;
    for (i = 0; i < TRAFFIC_MAX; i++) {
        const aircraft_t *a = &t->ac[i];
        const signed char(*sym)[2];
        short color;
        short lx = -1, ly = -1, lc = -1;
        if ((sel && a != sel) || !where(a, v, &px, &py)) continue;   /* selected: alone */
        if (a == sel && route && route->to_ok)   /* ahead: on to the destination */
            line2(v, s, a->x, a->y, route->to_x, route->to_y, screen_pen(C_ROUTE));
        if (a == sel && route && route->from_ok)   /* behind: from the departure */
            line2(v, s, route->from_x, route->from_y, path && path->n ? path->xy[0] : a->x,
                  path && path->n ? path->xy[1] : a->y, recent);
        if (a == sel && path) mv_polyline(v, s, &path->n, recent);   /* its whole path */
        for (k = 0; k < a->trail_n && !(a == sel && path); k++) {
            unsigned short age = (unsigned short)(sec - TRAIL_T(a, k));
            short tx, ty, c = age <= TRAIL_RECENT ? recent : older;
            if (age > TRAIL_SECONDS) break;   /* newest first: the rest are older */
            if (!inside(&v->clip, TRAIL_X(a, k), TRAIL_Y(a, k))) continue;
            tx = mv_x(v, TRAIL_X(a, k));
            ty = mv_y(v, TRAIL_Y(a, k));
            if (tx == lx && ty == ly && c == lc) continue;   /* zoomed out: many a pixel */
            if ((unsigned short)tx < (unsigned short)s->width && (unsigned short)ty < (unsigned short)s->height)
                plot(s, tx, ty, c);   /* gfx_pixel's bounds: a point on the clip can round past it */
            lx = tx;
            ly = ty;
            lc = c;
        }
        if (a == sel) {   /* selected: a square around it (the margin keeps it on the map) */
            short c = screen_pen(C_LABEL);
            gfx_box(s, px - 5, py - 5, px + 5, py - 5, c);
            gfx_box(s, px - 5, py + 5, px + 5, py + 5, c);
            gfx_box(s, px - 5, py - 4, px - 5, py + 4, c);
            gfx_box(s, px + 5, py - 4, px + 5, py + 4, c);
        }
        if (dots) {
            plot(s, px, py, recent);   /* recent: the aircraft colour */
            plot(s, px + 1, py, recent);
            plot(s, px, py + 1, recent);
            plot(s, px + 1, py + 1, recent);
            drawn++;
            continue;
        }
        color = screen_pen(a->flags & AF_EMERGENCY ? C_ALERT
                           : a->flags & AF_GROUND ? C_GROUND : C_AIRCRAFT);
        sym = sym_arrow[aspect][((a->track + 8) >> 4) & 15];
        gfx_line(s, px + sym[0][0], py + sym[0][1], px + sym[1][0], py + sym[1][1], color);
        gfx_line(s, px + sym[1][0], py + sym[1][1], px, py, color);
        gfx_line(s, px, py, px + sym[2][0], py + sym[2][1], color);
        gfx_line(s, px + sym[2][0], py + sym[2][1], px + sym[0][0], py + sym[0][1], color);
        taken[ntaken].x0 = px - 6;
        taken[ntaken].y0 = py - 6;
        taken[ntaken].x1 = px + 6;
        taken[ntaken].y1 = py + 6;
        ntaken++;
        drawn++;
    }
    if (!labels && !hover) return drawn;

    /* Labels: the small font on a dark box, like ATC tags */
    text_small(1);
    lh = text_height();
    for (i = 0; i < TRAFFIC_MAX; i++) {
        const aircraft_t *a = &t->ac[i];
        char alt[6];
        short lx, ly, w, h;
        if ((!labels && a != hover) || (sel && a != sel) || !where(a, v, &px, &py)) continue;
        ac_alt_label(a, alt);
        w = text_width(alt);
        if (text_width(a->callsign) > w) w = text_width(a->callsign);
        h = a->callsign[0] ? 2 * lh : lh;
        if (!place(v, px, py, w, h, &lx, &ly, a == hover)) continue;
        if (a == hover) {
            hover_box = taken[ntaken - 1];
            hover_owner = a;
        }
        gfx_box(s, lx - 1, ly - 1, lx + w, ly + h, bc);
        if (a->callsign[0]) {
            text_draw(s, lx, ly, a->callsign, lc, TEXT_OR);
            text_draw(s, lx, ly + lh, alt, lc, TEXT_OR);
        } else {
            text_draw(s, lx, ly, alt, lc, TEXT_OR);
        }
    }
    text_small(0);
    return drawn;
}
