/* demo.c: 3-7 aircraft, every one crosses the view, leaves, and comes
 * back somewhere else at another heading; payloads decode. */
#include <math.h>
#include <string.h>

#include "../../src/demo.c"
#include "../../src/rt.c"
#include "../../src/proj.c"
#include "../../src/traffic.c"
#include "check.h"

static int in(const cliprect *v, long x, long y) { return x >= v->x0 && x <= v->x1 && y >= v->y0 && y <= v->y1; }

int main(void)
{
    const cliprect view = {-32768, -20000, 32767, 20000};
    static demo_t d;
    static traffic_t t;
    unsigned char buf[3 + DEMO_MAX * AC_RECORD_SIZE];
    unsigned long seed;
    int counts[8] = {0}, i, k, bad_track = 0;

    for (seed = 1; seed <= 200; seed++) {
        demo_init(&d, &view, seed);
        CHECK(d.count >= DEMO_MIN && d.count <= DEMO_MAX);
        counts[d.count]++;
    }
    for (i = DEMO_MIN; i <= DEMO_MAX; i++) CHECK(counts[i] > 10);   /* all sizes occur */

    /* Headings match the direction of travel */
    CHECK(demo_track(0, 100) == 0 && demo_track(100, 0) == 64);
    CHECK(demo_track(0, -100) == 128 && demo_track(-100, 0) == 192);
    CHECK(demo_track(100, 100) == 32 && demo_track(-100, 100) == 224);

    demo_init(&d, &view, 42);
    {
        /* Follow each aircraft for an hour of simulated time */
        int crossings[DEMO_MAX] = {0}, was_in[DEMO_MAX] = {0};
        unsigned char last_track[DEMO_MAX];
        long last_x[DEMO_MAX];
        int same_restart = 0;
        for (k = 0; k < d.count; k++) last_track[k] = d.ac[k].track, last_x[k] = d.ac[k].fx >> 8;
        for (i = 0; i < 3600; i++) {
            short before = d.respawns;
            demo_step(&d);
            for (k = 0; k < d.count; k++) {
                demo_ac *a = &d.ac[k];
                long x = a->fx >> 8, y = a->fy >> 8;
                double want = atan2((double)a->vx, (double)a->vy) * 128 / M_PI;
                int diff = ((int)a->track - (int)((want < 0 ? want + 256 : want) + 0.5)) & 255;
                if (diff > 1 && diff < 255) bad_track++;
                if (in(&view, x, y)) was_in[k] = 1;
                if (a->age == 0) {                       /* just respawned */
                    CHECK(!in(&view, x, y));
                    if (was_in[k]) crossings[k]++;
                    if (a->track == last_track[k] && x == last_x[k]) same_restart++;
                    last_track[k] = a->track;
                    last_x[k] = x;
                    was_in[k] = 0;
                }
                CHECK(x > -40000 && x < 40000 && y > -40000 && y < 40000);
            }
            (void)before;
        }
        /* spawn -> target (40-80 s) -> out the far side: ~80-160 s a crossing */
        for (k = 0; k < d.count; k++) CHECK(crossings[k] >= 20);
        CHECK(same_restart == 0);
    }
    CHECK(bad_track == 0);

    /* The payload goes through the real traffic table */
    traffic_init(&t, 1000);
    CHECK(traffic_update(&t, buf, demo_payload(&d, buf), 1) == d.count);
    CHECK(t.count == d.count && strcmp(t.ac[0].callsign, "DEMO1") == 0);
    CHECK(strcmp(t.ac[0].type, "A320") == 0 && t.ac[0].gs >= 70 && t.ac[0].gs <= 120);
    return CHECK_DONE();
}
