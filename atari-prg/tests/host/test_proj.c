/* proj.c on the host: the 64-bit multiply is exact, the cosine table is
 * close to cos(), and projected points land within a map unit of the
 * floating-point projection mkmap.py uses. */
#include <math.h>
#include <stdlib.h>

#include "../../src/proj.c"
#include "check.h"

int main(void)
{
    proj_t p;
    long lat, lon;
    short x, y;
    int i, worst_cos = 0, worst_pt = 0;

    /* multiply: against 128-bit reference on random operands */
    srand(3);
    for (i = 0; i < 100000; i++) {
        long a = (long)((unsigned)rand() << 1 ^ rand()) % 400000000L - 200000000L;
        unsigned long k = (unsigned long)rand() % 300000UL;
        __int128 r = ((__int128)(a < 0 ? -a : a) * k + (1L << 23)) >> 24;
        long want = a < 0 ? -(long)r : (long)r;
        if (proj_mulsh(a, k, 24) != want) { CHECK(0); break; }
    }
    CHECK(proj_mulsh(-1, 1, 1) == -1 && proj_mulsh(3, 1, 1) == 2);

    for (lat = -89000000L; lat <= 89000000L; lat += 123457L) {
        int e = (int)fabs(proj_cos(lat) - cos(lat / 1e6 * M_PI / 180) * 65536);
        if (e > worst_cos) worst_cos = e;
    }
    CHECK(worst_cos <= 6);                 /* 1e-4 of full scale */

    /* Stockholm map, 10 m units, versus the double-precision projection */
    proj_init(&p, 59329300L, 18068600L, 10);
    for (lat = 56500000L; lat <= 62100000L; lat += 97531L)
        for (lon = 12700000L; lon <= 23400000L; lon += 86421L) {
            double fx = (lon - 18068600L) / 1e6 * 111320.0 * cos(59.3293 * M_PI / 180) / 10;
            double fy = (lat - 59329300L) / 1e6 * 110574.0 / 10;
            if (!proj_point(&p, lat, lon, &x, &y)) continue;
            if (fabs(fx - x) > worst_pt) worst_pt = (int)fabs(fx - x) + 1;
            if (fabs(fy - y) > worst_pt) worst_pt = (int)fabs(fy - y) + 1;
        }
    CHECK(worst_pt <= 2);                  /* within ~10-20 m */
    CHECK(proj_point(&p, 59329300L, 18068600L, &x, &y) && x == 0 && y == 0);
    CHECK(!proj_point(&p, 69000000L, 18068600L, &x, &y));   /* > 327 km north */

    /* 100 m units reach the whole of Sweden from its middle */
    proj_init(&p, 62000000L, 16000000L, 100);
    CHECK(proj_point(&p, 69000000L, 20500000L, &x, &y) && y > 7700 && y < 7750);
    CHECK(proj_point(&p, 55300000L, 13000000L, &x, &y) && x < 0 && y < -7400);

    /* 1 km units: Russia from Moscow to Vladivostok, within a unit of the
     * scaled 100 m result */
    {
        proj_t p1, p100;
        short x1, y1, x100, y100;
        proj_init(&p1, 60000000L, 90000000L, 1000);
        proj_init(&p100, 60000000L, 90000000L, 100);
        CHECK(proj_point(&p1, 55750000L, 37620000L, &x1, &y1) && x1 < -2900 && x1 > -3000);   /* Moscow */
        CHECK(proj_point(&p1, 43120000L, 131880000L, &x1, &y1) && x1 > 2300 && y1 < -1800);  /* Vladivostok */
        CHECK(proj_point(&p1, 53020000L, 158650000L, &x1, &y1) && x1 > 3800);             /* Kamchatka */
        CHECK(!proj_point(&p100, 53020000L, 158650000L, &x100, &y100));   /* 100 m units do not reach */
        CHECK(proj_point(&p100, 60500000L, 91000000L, &x100, &y100) && proj_point(&p1, 60500000L, 91000000L, &x1, &y1));
        CHECK(x1 * 10 - x100 <= 10 && x100 - x1 * 10 <= 10 && y1 * 10 - y100 <= 10 && y100 - y1 * 10 <= 10);
    }

    /* Antimeridian */
    proj_init(&p, 0, 179900000L, 10);
    CHECK(proj_point(&p, 0, -179900000L, &x, &y) && x == 2226);
    if (worst_cos > 6 || worst_pt > 2) printf("worst cos %d, worst point %d\n", worst_cos, worst_pt);
    /* The inverse lands within a unit of where it started, both unit sizes */
    {
        static const short pts[][2] = {{0, 0}, {1020, -3180}, {-12000, 7700}, {32000, -32000}, {-1, 1}};
        short u, i2;
        for (u = 0; u < 2; u++) {
            proj_init(&p, 62200000L, 17500000L, u ? 100 : 10);
            for (i2 = 0; i2 < 5; i2++) {
                long lat, lon;
                short x = pts[i2][0], y = pts[i2][1];
                proj_unpoint(&p, x, y, &lat, &lon);
                if (proj_point(&p, lat, lon, &x, &y))
                    CHECK(x - pts[i2][0] <= 1 && pts[i2][0] - x <= 1 && y - pts[i2][1] <= 1 && pts[i2][1] - y <= 1);
                else
                    CHECK(0);
            }
        }
    }
    return CHECK_DONE();
}
