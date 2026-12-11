/* v2 fill and outlines on the 68000, in each resolution: the sample map's
 * island with a lake (a hole and a lake polygon over it), then the Sweden
 * overview with the land speckle pattern, each followed by its shores.
 * t_fill.check redraws both with tools/fillref.py and compares. */
#include "dump.h"
#include "gfx.h"
#include "mapview.h"
#include "testlib.h"

static const unsigned short speckle[4] = {0x8888, 0x0000, 0x2222, 0x0000};
static long hz200(void) { return *(volatile long *)0x4ba; }

static void scene(screen_t *s, map_t *m, short range, const char *dumpname, const char *what)
{
    mapview_t v;
    short maxc = (short)((1 << s->planes) - 1), land = 1, land2 = maxc, lake = maxc > 1 ? 2 : 0;
    long t0;
    gfx_clear(s, 0);
    mv_init(&v, s, 0, 0, s->width, s->height - 10, 0, 0, range);
    t0 = Supexec(hz200);
    mv_fill_map(&v, s, m, land, land2, speckle, lake);
    mv_draw_map(&v, s, m, maxc);
    t0 = Supexec(hz200) - t0;
    t_puts(what); t_dec(t0); t_puts("\r\n");
    screen_flip();
    t_check(dump_screen(dumpname) == 0);
}

int main(void)
{
    screen_t *s;
    map_t sample, sweden;
    t_open();
    t_check(map_load("C:\\SAMPLE2.MAP", &sample) == MAP_OK);
    t_check(map_load("C:\\SWEDEN.MAP", &sweden) == MAP_OK);
    t_check(screen_init() == 0);
    s = screen_back();
    scene(s, &sample, 3000, "C:\\SAMPLE.BIN", "sample, ticks: ");
    s = screen_back();
    scene(s, &sweden, sweden.range_dam, "C:\\SWEDEN.BIN", "Sweden overview fill + outlines, ticks: ");
    screen_exit();
    return t_done();
}
