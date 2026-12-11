/* A country map in 200 m units on the 68000 (mkcountry.py RU, built into
 * build/RU.MAP): loads, and the overview outlines and a filled 200 km
 * view around Moscow draw, the aircraft projection in the same units. */
#include "gfx.h"
#include "mapview.h"
#include "proj.h"
#include "testlib.h"

static long hz200(void) { return *(volatile long *)0x4ba; }

int main(void)
{
    screen_t *s;
    map_t m;
    mapview_t v;
    proj_t p;
    short mx, my;
    long t0;

    t_open();
    t_check(map_load("C:\\RU.MAP", &m) == MAP_OK);
    t_check(m.version == 2 && m.unit_m == 200 && !memcmp(m.name, "Europe: Russia", 15));
    proj_init(&p, m.lat6, m.lon6, (short)m.unit_m);
    t_check(proj_point(&p, 55755800L, 37617300L, &mx, &my));   /* Moscow: west of the centre */
    t_check(mx < -10000 && mx > -20000);
    t_check(screen_init() == 0);
    s = screen_back();

    gfx_clear(s, 0);
    mv_init(&v, s, 0, 0, s->width, s->height - 10, 0, 0, m.range_dam);
    t0 = Supexec(hz200);
    mv_draw_map(&v, s, &m, 1);
    t_puts("overview outlines, ticks: "); t_dec(Supexec(hz200) - t0); t_puts("\r\n");

    gfx_clear(s, 0);   /* Moscow at 200 km: land nearly everywhere */
    mv_init(&v, s, 0, 0, s->width, s->height - 10, mx, my, 1000);
    t0 = Supexec(hz200);
    mv_fill_map(&v, s, &m, 1, 1, 0, 0);
    t_puts("detail fill at 200 km, ticks: "); t_dec(Supexec(hz200) - t0); t_puts("\r\n");
    {
        const unsigned short *w = (const unsigned short *)s->base;
        long i, set = 0;
        for (i = 0; i < 16000; i++) set += w[i] != 0;
        t_check(set > 3000);   /* of 4000 plane-0 words in ST Low */
    }
    screen_exit();
    return t_done();
}
