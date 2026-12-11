/* No ESP32 on the port: the program probes three times a second apart,
 * shows the map with "ERR: 01" (no ESP32), and keeps probing every 10 s. */
#include "app.h"
#include "rt.h"
#include "testlib.h"

static long hz200(void) { return *(volatile long *)0x4ba; }
static long start;

static int on_tick(app_t *a)
{
    char right[40];
    /* Timed from the first hello, so start-up time does not matter */
    if (!start) {
        if (a->link.hellos) start = Supexec(hz200);
        return 0;
    }
    if (Supexec(hz200) - start < 200L * 24) return 0;   /* 24 s after the first */
    status_right(&a->status, right);
    t_check(a->link.state == LK_OFFLINE);
    t_check(a->link.hellos == 5);                       /* 0, 1, 2 s, then 12, 22 s */
    /* (the map load before link_init takes about a second of the 25) */
    t_check(a->status.link == LINK_NONE && memcmp(right, "Z0/3  ERR: 01", 14) == 0);   /* STHLM.MAP: 3 steps */
    t_check(a->updates == 0);
    return 1;
}

int main(void)
{
    static const app_opts o = {"C:\\STHLM.MAP", 0, on_tick, 0, 0, 0, 0};
    t_open();
    t_check(app_run(&o) == 0);
    return t_done();
}
