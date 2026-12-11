/* zoom.c: steps in 10 m and 100 m units, in-between ranges, the ends. */
#include "../../src/zoom.c"
#include "check.h"

int main(void)
{
    CHECK(zoom_step(20000, 10, -1) == 10000 && zoom_step(20000, 10, 1) == 32000);
    CHECK(zoom_step(32000, 10, 1) == 32000);            /* 500 km does not fit 10 m units */
    CHECK(zoom_step(2500, 10, -1) == 2500);             /* 25 km is the closest */
    CHECK(zoom_step(15000, 10, -1) == 10000 && zoom_step(15000, 10, 1) == 20000);
    CHECK(zoom_step(7800, 100, 1) == 8000 && zoom_step(7800, 100, -1) == 5000);
    CHECK(zoom_step(8000, 100, 1) == 12500 && zoom_step(250, 100, -1) == 250);   /* 1250 km */
    CHECK(zoom_step(20000, 100, 1) == 32000 && zoom_step(32000, 100, 1) == 32000);  /* 5000 km does not fit */
    /* 1 km units (a big country): 5000 km out, 25 km in */
    CHECK(zoom_step(5000, 1000, 1) == 5000 && zoom_step(3200, 1000, 1) == 5000 && zoom_step(50, 1000, -1) == 25);
    /* Levels: 0 the whole map, then each step below it */
    {
        short m;
        CHECK(zoom_level(7800, 7800, 100, &m) == 0 && m == 6);   /* SWEDEN.MAP: 500 ... 25 km */
        CHECK(zoom_level(5000, 7800, 100, &m) == 1 && zoom_level(1000, 7800, 100, &m) == 4);
        CHECK(zoom_level(250, 7800, 100, &m) == 6);
        CHECK(zoom_level(20000, 20000, 10, &m) == 0 && m == 3);  /* a 200 km v1 map: 100, 50, 25 */
    }
    return CHECK_DONE();
}
