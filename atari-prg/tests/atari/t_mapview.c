/* The Stockholm map drawn in each resolution: the whole 200 km view, then
 * a zoomed, off-centre view in an inset. t_mapview.check redraws both
 * with tools/mapref.py and compares pixel for pixel; keep them in sync. */
#include "dump.h"
#include "gfx.h"
#include "mapview.h"
#include "testlib.h"

static long hz200(void) { return *(volatile long *)0x4ba; }
static unsigned char layer[SCREEN_BYTES];

int main(void)
{
    long t0;
    screen_t *s;
    map_t m;
    mapview_t v;
    short maxc, iw, ih;

    t_open();
    t_check(screen_init() == 0);
    s = screen_back();
    maxc = (short)((1 << s->planes) - 1);
    t_check(map_load("C:\\STHLM.MAP", &m) == MAP_OK);

    gfx_clear(s, 0);
    mv_init(&v, s, 0, 0, s->width, s->height - 12, 0, 0, 20000);
    t_check(mv_x(&v, 0) == s->width / 2 && mv_y(&v, 0) == (s->height - 12) / 2);
    t0 = Supexec(hz200);
    mv_draw_map(&v, s, &m, 1);
    t0 = Supexec(hz200) - t0;
    t_puts("full map draw, 5 ms ticks: ");
    t_dec(t0);
    t_puts("\r\n");
    t_check(t0 < 250);   /* 188 in ST Low at 8 MHz; was 417 before B-32 */

    iw = s->width / 3;
    ih = s->height / 3;
    mv_init(&v, s, 8, 8, iw, ih, 2000, -1500, 3000);
    mv_draw_map(&v, s, &m, maxc);

    /* Cached-layer frame: one 32000-byte copy */
    t0 = Supexec(hz200);
    gfx_copy(layer, s->base);
    gfx_copy(layer, s->base);
    t0 = Supexec(hz200) - t0;
    t_puts("two layer copies, ticks: ");
    t_dec(t0);
    t_puts("\r\n");
    t_check(t0 < 12);    /* ~4 ticks (21 ms) each */

    screen_flip();
    t_check(dump_screen("C:\\SCREEN.BIN") == 0);
    screen_exit();
    return t_done();
}
