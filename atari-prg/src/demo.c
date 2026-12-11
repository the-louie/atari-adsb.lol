#include "demo.h"

#include "proto.h"
#include "rt.h"
#include "symbols.h"

#define MARGIN 1500L   /* decametres outside the view where aircraft appear */

static unsigned long rnd(demo_t *d)
{
    d->seed = d->seed * 1103515245UL + 12345UL;
    return d->seed >> 8;
}

static long range(demo_t *d, long lo, long hi) { return lo + (long)(rnd(d) % (unsigned long)(hi - lo + 1)); }

unsigned char demo_track(long dx, long dy)
{
    unsigned long ax = (unsigned long)(dx < 0 ? -dx : dx), ay = (unsigned long)(dy < 0 ? -dy : dy);
    unsigned char t;
    if (!ax && !ay) return 0;
    /* angle from the y axis towards x, 0..64 */
    if (ay >= ax) t = sym_atan[(ax * 64 + ay / 2) / ay];
    else t = (unsigned char)(64 - sym_atan[(ay * 64 + ax / 2) / ax]);
    if (dx >= 0 && dy >= 0) return t;
    if (dx >= 0) return (unsigned char)(128 - t);
    if (dy < 0) return (unsigned char)(128 + t);
    return (unsigned char)(256 - t);
}

static void spawn(demo_t *d, demo_ac *a)
{
    const cliprect *v = &d->view;
    long x0 = v->x0 - MARGIN, x1 = v->x1 + MARGIN, y0 = v->y0 - MARGIN, y1 = v->y1 + MARGIN;
    long sx, sy, tx, ty, w = v->x1 - v->x0, h = v->y1 - v->y0;
    short side = (short)(rnd(d) & 3);
    /* A point on the ring just outside the view... */
    switch (side) {
    case 0: sx = range(d, x0, x1); sy = y1; break;   /* north */
    case 1: sx = x1; sy = range(d, y0, y1); break;   /* east */
    case 2: sx = range(d, x0, x1); sy = y0; break;   /* south */
    default: sx = x0; sy = range(d, y0, y1); break;  /* west */
    }
    /* ...aimed at a point in the middle half of the view, so the line
     * crosses it well inside rather than clipping a corner. */
    tx = range(d, v->x0 + w / 4, v->x1 - w / 4);
    ty = range(d, v->y0 + h / 4, v->y1 - h / 4);
    a->life = (short)range(d, 40, 80);           /* seconds to reach the target */
    a->fx = sx << 8;
    a->fy = sy << 8;
    a->vx = ((tx - sx) << 8) / a->life;
    a->vy = ((ty - sy) << 8) / a->life;
    a->track = demo_track(tx - sx, ty - sy);
    a->gs = (unsigned char)range(d, 70, 120);    /* 280-480 kt, in 4 kt units */
    a->alt = (short)(range(d, 8, 39) * 40);      /* FL080-FL390, 25 ft units */
    a->entered = 0;
    a->age = 0;
    d->respawns++;
}

void demo_init(demo_t *d, const cliprect *view, unsigned long seed)
{
    short i;
    memset(d, 0, sizeof *d);
    d->seed = seed ? seed : 1;
    d->view = *view;
    d->count = (short)range(d, DEMO_MIN, DEMO_MAX);
    for (i = 0; i < d->count; i++) {
        d->ac[i].n = (unsigned char)(i + 1);
        spawn(d, &d->ac[i]);
        /* Stagger them so they do not all arrive together */
        d->ac[i].fx += d->ac[i].vx * (i * 7);
        d->ac[i].fy += d->ac[i].vy * (i * 7);
    }
    d->respawns = 0;
}

static int inside(const cliprect *v, long x, long y)
{
    return x >= v->x0 && x <= v->x1 && y >= v->y0 && y <= v->y1;
}

void demo_step(demo_t *d)
{
    short i;
    for (i = 0; i < d->count; i++) {
        demo_ac *a = &d->ac[i];
        long x, y;
        a->fx += a->vx;
        a->fy += a->vy;
        a->age++;
        x = a->fx >> 8;
        y = a->fy >> 8;
        if (inside(&d->view, x, y)) a->entered = 1;
        else if (a->entered || a->age > 3 * a->life) spawn(d, a);
    }
}

unsigned short demo_payload(const demo_t *d, unsigned char *buf)
{
    short i;
    unsigned char *r = buf + 3;
    buf[0] = (unsigned char)d->count;
    buf[1] = buf[2] = 0;
    for (i = 0; i < d->count; i++, r += AC_RECORD_SIZE) {
        const demo_ac *a = &d->ac[i];
        long x = a->fx >> 8, y = a->fy >> 8;
        if (x < -32768) x = -32768;
        if (x > 32767) x = 32767;
        if (y < -32768) y = -32768;
        if (y > 32767) y = 32767;
        memset(r, ' ', AC_RECORD_SIZE);
        r[0] = 0xde; r[1] = 0x00; r[2] = a->n;   /* ICAO DE00xx: not a real block */
        memcpy(r + 3, "DEMO", 4);
        r[7] = (unsigned char)('0' + a->n);
        r[11] = (unsigned char)(x >> 8); r[12] = (unsigned char)x;
        r[13] = (unsigned char)(y >> 8); r[14] = (unsigned char)y;
        r[15] = (unsigned char)(a->alt >> 8); r[16] = (unsigned char)a->alt;
        r[17] = a->track;
        r[18] = a->gs;
        r[19] = 0;
        r[20] = 0;
        memcpy(r + 21, "A320", 4);
    }
    return (unsigned short)(3 + d->count * AC_RECORD_SIZE);
}
