/* SWEDEN.MAP on the 68000: loads, and the overview and a detail view draw
 * (outlines until the fill lands); logs the drawing times. */
#include "gfx.h"
#include "mapview.h"
#include "testlib.h"

static long hz200(void) { return *(volatile long *)0x4ba; }

int main(void)
{
    screen_t *s;
    map_t m;
    mapview_t v;
    long t0;

    t_open();
    t_check(map_load("C:\\SWEDEN.MAP", &m) == MAP_OK);
    t_check(m.version == 2 && m.unit_m == 100 && m.nsect == 14 && m.range_dam == 7800);
    t_check(screen_init() == 0);
    s = screen_back();

    gfx_clear(s, 0);
    mv_init(&v, s, 0, 0, s->width, s->height - 10, 0, 0, m.range_dam);
    t0 = Supexec(hz200);
    mv_draw_map(&v, s, &m, 1);
    t0 = Supexec(hz200) - t0;
    t_puts("overview outlines, ticks: "); t_dec(t0); t_puts("\r\n");

    gfx_clear(s, 0);   /* Stockholm at 200 km: detail level */
    mv_init(&v, s, 0, 0, s->width, s->height - 10, 1020, -3180, 2000);
    t0 = Supexec(hz200);
    mv_draw_map(&v, s, &m, 1);
    t0 = Supexec(hz200) - t0;
    t_puts("detail outlines at 200 km, ticks: "); t_dec(t0); t_puts("\r\n");
    screen_exit();
    return t_done();
}
