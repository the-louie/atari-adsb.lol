/* The Empire look in each resolution: the Sweden overview and Stockholm at
 * 200 km through mv_render (fill, speckle, shores, borders, markers).
 * t_look.check rebuilds both with tools/fillref.py and compares. */
#include "dump.h"
#include "fontdump.h"
#include "mapview.h"
#include "panel.h"
#include "status.h"
#include "testlib.h"
#include "text.h"

static long hz200(void) { return *(volatile long *)0x4ba; }

static long scene(screen_t *s, map_t *m, short cx, short cy, short range, const char *name, short shores)
{
    mapview_t v;
    mapstyle_t st;
    long t0 = Supexec(hz200);
    mv_init(&v, s, panel_width(s), 0, s->width - panel_width(s), s->height - status_height(), cx, cy,
            range);   /* the app's map area, right of the side panel */
    mv_style(s, &st);
    st.shores = shores;
    mv_render(&v, s, m, &st);
    t0 = Supexec(hz200) - t0;
    t_puts(name); t_puts(" ticks: "); t_dec(t0); t_puts("\r\n");
    screen_flip();
    t_check(dump_screen(name) == 0);
    return t0;
}

int main(void)
{
    map_t m;
    screen_t *s;
    t_open();
    t_check(map_load("C:\\SWEDEN.MAP", &m) == MAP_OK);
    t_check(screen_init() == 0);
    s = screen_back();
    t_check(text_init(s) == 0);
    dump_font();
    /* 884 ticks in ST Low when it was filled on the Atari */
    t_check(scene(screen_back(), &m, 0, 0, m.range_dam, "C:\\OVER.BIN", 1) < 100);
    scene(screen_back(), &m, 1020, -3180, 2000, "C:\\STHLM.BIN", 1);
    scene(screen_back(), &m, 1020, -3180, 2000, "C:\\NOSHORE.BIN", 0);   /* as from zoom level 3 */
    screen_exit();
    return t_done();
}
