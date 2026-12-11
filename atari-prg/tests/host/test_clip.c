/* clip.c against a floating-point Liang-Barsky reference on random
 * segments over the whole int16 map range: same visibility (except
 * segments that only graze a corner), endpoints within two units. */
#include <math.h>
#include <stdlib.h>

#include "../../src/clip.c"
#include "check.h"

static cliprect R = {-3000, -2000, 3000, 2000};

/* Reference: returns 0 if invisible, else clipped endpoints */
static int ref(double *x0, double *y0, double *x1, double *y1)
{
    double dx = *x1 - *x0, dy = *y1 - *y0, t0 = 0, t1 = 1;
    double p[4] = {-dx, dx, -dy, dy};
    double q[4] = {*x0 - R.x0, R.x1 - *x0, *y0 - R.y0, R.y1 - *y0};
    int i;
    for (i = 0; i < 4; i++) {
        if (p[i] == 0) {
            if (q[i] < 0) return 0;
        } else {
            double t = q[i] / p[i];
            if (p[i] < 0) { if (t > t1) return 0; if (t > t0) t0 = t; }
            else { if (t < t0) return 0; if (t < t1) t1 = t; }
        }
    }
    *x1 = *x0 + t1 * dx; *y1 = *y0 + t1 * dy;
    *x0 = *x0 + t0 * dx; *y0 = *y0 + t0 * dy;
    return 1;
}

/* One unit of rounding, plus: a line crossing a corner at a shallow angle
 * can round onto the inner side of the second edge and stop up to ~2 units
 * early along it (seen: ref x -2998.2, got -3000 on the y edge). */
static int near(double a, long b) { return fabs(a - (double)b) <= 2.0; }

static int inside(long x, long y) { return x >= R.x0 && x <= R.x1 && y >= R.y0 && y <= R.y1; }

static long rnd(long span) { return (long)(rand() % (2 * span + 1)) - span; }

int main(void)
{
    int i, disagree = 0, bad_end = 0, outside = 0;

    { /* fully inside, fully outside, crossing */
        short ax = 10, ay = 10, bx = 300, by = 190;
        CHECK(clip_line(&ax, &ay, &bx, &by, &R) && ax == 10 && by == 190);
        ax = -5000; ay = -5000; bx = -4000; by = 9000;
        CHECK(!clip_line(&ax, &ay, &bx, &by, &R));
        ax = -10000; ay = 100; bx = 10000; by = 100;
        CHECK(clip_line(&ax, &ay, &bx, &by, &R));
        CHECK(ax == -3000 && bx == 3000 && ay == 100 && by == 100);
    }
    { /* the full int16 range: deltas of 65535 must not overflow.
       * This diagonal is y = -x - 1. */
        short ax = -32768, ay = 32767, bx = 32767, by = -32768;
        CHECK(clip_line(&ax, &ay, &bx, &by, &R));
        CHECK(ax == -2001 && ay == 2000 && bx == 1999 && by == -2000);
    }

    srand(1);
    for (i = 0; i < 300000; i++) {
        long span = i % 3 == 0 ? 4000 : i % 3 == 1 ? 12000 : 32767;
        short ax = (short)rnd(span), ay = (short)rnd(span), bx = (short)rnd(span), by = (short)rnd(span);
        double fx0 = ax, fy0 = ay, fx1 = bx, fy1 = by;
        int want = ref(&fx0, &fy0, &fx1, &fy1);
        int got = clip_line(&ax, &ay, &bx, &by, &R);
        if (got && (!inside(ax, ay) || !inside(bx, by))) outside++;
        if (want != got) {
            if (want && hypot(fx1 - fx0, fy1 - fy0) > 1.5) disagree++;
            continue;
        }
        if (got && !(near(fx0, ax) && near(fy0, ay) && near(fx1, bx) && near(fy1, by)))
            bad_end++;
    }
    CHECK(outside == 0);
    CHECK(disagree == 0);
    CHECK(bad_end == 0);
    if (outside || disagree || bad_end)
        printf("outside %d, disagree %d, bad endpoints %d\n", outside, disagree, bad_end);
    return CHECK_DONE();
}
