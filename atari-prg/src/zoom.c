#include "zoom.h"

static const unsigned short steps_km[] = {25, 50, 100, 200, 320, 500, 800, 1250, 2000, 3200, 5000};
#define NSTEPS ((short)(sizeof steps_km / sizeof steps_km[0]))

unsigned short zoom_step(unsigned short range, unsigned short unit_m, int dir)
{
    short i;
    if (dir < 0) {
        for (i = NSTEPS - 1; i >= 0; i--) {
            long u = (long)steps_km[i] * 1000 / unit_m;
            if (u < range && u <= 32767) return (unsigned short)u;
        }
    } else {
        for (i = 0; i < NSTEPS; i++) {
            long u = (long)steps_km[i] * 1000 / unit_m;
            if (u > range && u <= 32767) return (unsigned short)u;
        }
    }
    return range;
}

short zoom_level(unsigned short range, unsigned short map_range, unsigned short unit_m, short *levels)
{
    short i, m = 0, n = 0;
    for (i = 0; i < NSTEPS; i++) {
        long u = (long)steps_km[i] * 1000 / unit_m;
        if (u < map_range && u <= 32767) {
            m++;
            if (u >= range) n++;
        }
    }
    *levels = m;
    return range >= map_range ? 0 : n;
}
