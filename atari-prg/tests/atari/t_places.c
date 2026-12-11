/* M on SWEDEN.MAP: a list of its airports by name; Down to "JKG ..." and
 * Enter go to Jönköping at 200 km, as a click on its marker does. */
#include "app.h"
#include "dump.h"
#include "mapfile.h"
#include "rt.h"
#include "testlib.h"

static short step, downs, jkg_x, jkg_y;

static long get_key(app_t *a)
{
    if (a->in_offer) return 0x0001001bL;   /* Esc: no ESP32 here */
    if (step == 1) {
        step = 2;
        return 0x0032006dL;               /* m */
    }
    if (step == 3) {
        if (downs > 0) {
            downs--;
            return 0x00500000L;           /* Down */
        }
        step = 4;
        return 0x001c000dL;               /* Return */
    }
    return -1;
}

static int on_frame(app_t *a)
{
    short i;
    if (step == 0) {
        step = 1;
    } else if (step == 2 && a->in_places) {
        t_check(a->places.count == 38);
        for (i = 1; i < a->places.count; i++)   /* sorted by name */
            t_check(memcmp(a->place_names[i - 1], a->place_names[i], 3) < 0);
        downs = -1;
        for (i = 0; i < a->places.count; i++)
            if (!memcmp(a->place_names[i], "JKG J", 5)) downs = i;
        t_check(downs > 0);
        dump_screen("C:\\PLACES.BIN");
        step = 3;
    } else if (step == 4 && !a->in_places && a->cx == jkg_x) {
        t_check(a->cy == jkg_y && a->range_dam == 2000);
        dump_screen("C:\\JKG.BIN");
        step = 5;
        return 1;
    }
    return 0;
}

int main(void)
{
    static const app_opts o = {"C:\\SWEDEN.MAP", on_frame, 0, get_key, 0, 0, 0};
    map_t m;
    unsigned short i, k;
    t_open();
    t_check(map_load("C:\\SWEDEN.MAP", &m) == MAP_OK);
    for (i = 0; i < m.nsect; i++)
        if (m.sect[i].kind == MS_POINTS) {
            const unsigned char *q = m.sect[i].data;
            for (k = 0; k < m.sect[i].count; k++, q += 6 + q[1] + (q[1] & 1))
                if (q[1] > 3 && !memcmp(q + 6, "JKG ", 4)) {
                    jkg_x = ((const short *)q)[1];
                    jkg_y = ((const short *)q)[2];
                }
        }
    map_free(&m);
    t_check(jkg_x != 0);
    t_check(app_run(&o) == 0);
    t_check(step == 5);
    return t_done();
}
