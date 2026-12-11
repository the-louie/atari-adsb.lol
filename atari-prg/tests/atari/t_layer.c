/* The map layer's cost per zoom step, centred on Arlanda as a click there
 * would be, in ST Low at 8 MHz: clear, fill, shores and borders, the
 * whole render (markers included). Prints "layer <km> <what> <ticks>";
 * a regression guard on the 200 km render (B-81). */
#include "gfx.h"
#include "mapfile.h"
#include "mapview.h"
#include "panel.h"
#include "rt.h"
#include "status.h"
#include "testlib.h"
#include "text.h"

static long hz200(void) { return *(volatile long *)0x4ba; }

static void say(short km, const char *what, long v)
{
    t_puts("layer ");
    t_dec(km);
    t_puts(" ");
    t_puts(what);
    t_puts(" ");
    t_dec(v);
    t_puts("\r\n");
}

int main(void)
{
    static const short km[] = {500, 320, 200, 100, 50, 25};
    map_t m;
    screen_t *s;
    mapview_t v;
    mapstyle_t st;
    short i, k, ax = 0, ay = 0;
    long t0, r200 = 0;
    t_open();
    t_check(map_load("C:\\SWEDEN.MAP", &m) == MAP_OK);
    for (i = 0; i < m.nsect; i++)
        if (m.sect[i].kind == MS_POINTS) {
            const unsigned char *q = m.sect[i].data;
            for (k = 0; k < m.sect[i].count; k++, q += 6 + q[1] + (q[1] & 1))
                if (q[1] > 3 && !memcmp(q + 6, "ARN ", 4)) {
                    ax = ((const short *)q)[1];
                    ay = ((const short *)q)[2];
                }
        }
    t_check(screen_init() == 0);
    s = screen_back();
    text_init(s);
    mv_style(s, &st);
    for (i = 0; i < 6; i++) {
        mv_init(&v, s, panel_width(s), 0, s->width - panel_width(s), s->height - status_height(), ax, ay,
                (unsigned short)(km[i] * 10));
        t0 = Supexec(hz200);
        gfx_clear(s, st.sea);
        say(km[i], "clear", Supexec(hz200) - t0);
        t0 = Supexec(hz200);
        mv_fill_map(&v, s, &m, st.land, st.land2, st.has_pat ? st.pat : 0, st.lake);
        say(km[i], "fill", Supexec(hz200) - t0);
        t0 = Supexec(hz200);
        mv_draw_map(&v, s, &m, st.shore);
        say(km[i], "outlines", Supexec(hz200) - t0);
        t0 = Supexec(hz200);
        mv_render(&v, s, &m, &st);
        t0 = Supexec(hz200) - t0;
        say(km[i], "render", t0);
        if (km[i] == 200) r200 = t0;
    }
    screen_exit();
    t_check(r200 > 0 && r200 < 240);   /* 211 after B-81 (was 254) */
    return t_done();
}
