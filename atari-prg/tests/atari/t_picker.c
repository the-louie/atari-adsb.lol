/* The GEM file selector picks the location: at start (two maps on C:,
 * no SWEDEN.MAP) the test's key injector types SAMPLE2.MAP; M on it lists
 * its airports, and M again in that list opens the selector, where it
 * types STHLM.MAP. The status line shows each map's name. */
#include "app.h"
#include "dump.h"
#include "rt.h"
#include "testlib.h"

static short step;

static void marker(const char *name)
{
    long h = Fcreate(name, 0);
    Fclose((short)h);
}

static long get_key(app_t *a)
{
    if (a->in_offer) return 0x0001001bL;   /* Esc: no ESP32 here */
    if (step == 1) {
        step = 2;
        return 0x0032006dL;   /* m: the airport list */
    }
    if (step == 3) {
        step = 4;
        marker("C:\\FSEL2.UP");
        return 0x0032006dL;   /* m in the list: the file selector */
    }
    return -1;
}

static int on_frame(app_t *a)
{
    if (step == 0) {
        t_check(memcmp(a->status.place, "Sample", 7) == 0);
        t_check(a->range_dam == 7700);
        dump_screen("C:\\SAMPLE.BIN");
        step = 1;
    } else if (step == 2 && a->in_places) {
        t_check(a->places.count == 1 && !memcmp(a->place_names[0], "ARN", 4));
        step = 3;
    } else if (step == 4 && a->range_dam == 20000) {
        t_check(!a->in_places && a->status.place[0] == 0);   /* STHLM.MAP has no name */
        t_check(a->traffic.count == 0);
        dump_screen("C:\\STHLM.BIN");
        step = 5;
        return 1;
    }
    return 0;
}

int main(void)
{
    static const app_opts o = {0, on_frame, 0, get_key, 0, 0, 0};   /* map: choose */
    t_open();
    marker("C:\\FSEL1.UP");
    t_check(app_run(&o) == 0);
    t_check(step == 5);
    return t_done();
}
