/* A v2 map on the 68000: loads, and draws its detail-level outlines with
 * the island's lake and the border, in 100 m units. */
#include "gfx.h"
#include "mapview.h"
#include "testlib.h"

int main(void)
{
    screen_t *s;
    map_t m;
    mapview_t v;
    const unsigned short *w;
    long ink = 0, i;

    t_open();
    t_check(map_load("C:\\SAMPLE2.MAP", &m) == MAP_OK);
    t_check(m.version == 2 && m.unit_m == 100 && m.nsect == 5 && m.range_dam == 7700);
    t_check(m.sect[4].kind == MS_POINTS && m.sect[4].count == 2);
    t_check(screen_init() == 0);
    s = screen_back();
    gfx_clear(s, 0);
    mv_init(&v, s, 0, 0, s->width, s->height, 0, 0, 3000);   /* 300 km: detail level */
    mv_draw_map(&v, s, &m, 1);
    for (w = (const unsigned short *)s->base, i = 0; i < SCREEN_BYTES / 2; i++, w++)
        if (*w) ink++;
    screen_exit();
    t_check(ink > 50);   /* something was drawn */
    return t_done();
}
