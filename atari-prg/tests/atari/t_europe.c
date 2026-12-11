/* EUROPE.MAP on the 68000: loads, the overview outlines and a filled
 * detail view around Paris draw; logs the times. */
#include "dump.h"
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
    t_check(map_load("C:\\EUROPE.MAP", &m) == MAP_OK);
    t_check(m.version == 2 && m.unit_m == 100 && m.nsect == 14 && m.range_dam == 20000);
    t_check(screen_init() == 0);
    s = screen_back();

    gfx_clear(s, 0);
    mv_init(&v, s, 0, 0, s->width, s->height - 10, 0, 0, m.range_dam);
    t0 = Supexec(hz200);
    mv_draw_map(&v, s, &m, 1);
    t0 = Supexec(hz200) - t0;
    t_puts("overview outlines, ticks: "); t_dec(t0); t_puts("\r\n");

    gfx_clear(s, 0);   /* Paris at 200 km: the detail fill */
    mv_init(&v, s, 0, 0, s->width, s->height - 10, -5125, -4578, 2000);
    t0 = Supexec(hz200);
    mv_fill_map(&v, s, &m, 1, 1, 0, 0);
    t0 = Supexec(hz200) - t0;
    {   /* land around Paris: most of the view */
        const unsigned short *w = (const unsigned short *)s->base;
        long i, set = 0;
        for (i = 0; i < 16000; i++) set += w[i] != 0;
        t_check(set > 2000);   /* of 4000 plane-0 words in ST Low */
    }
    screen_flip();
    dump_screen("C:\\PARIS.BIN");
    t_puts("detail fill at 200 km, ticks: "); t_dec(t0); t_puts("\r\n");
    screen_exit();
    return t_done();
}
