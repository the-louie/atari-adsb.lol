/* acdraw.c in each resolution: arrows for several headings, a trail,
 * emergency and ground colours, labels (including one flipped left at the
 * right edge), and aircraft outside the view left out. t_acdraw.check
 * redraws the same picture on the host; keep TRAFFIC in sync with it. */
#include "acdraw.h"
#include "dump.h"
#include "fontdump.h"
#include "gfx.h"
#include "rt.h"
#include "testlib.h"
#include "text.h"

struct ac { unsigned long icao; const char *cs; short x, y, alt25; unsigned char trk, flags; };
static const struct ac TRAFFIC[] = {
    {0x4ACA12, "SAS1432", 0, 0, 1440, 0, 0},
    {0x000002, "", 5000, -3000, 140, 64, 0},
    {0x000003, "SOS7700", -8000, 6000, 400, 160, AF_EMERGENCY},
    {0x000004, "TAXI1", 2000, 1000, 0, 200, AF_GROUND},
    {0x000005, "EDGE", 0, 0, 800, 96, 0},     /* x set at run time: right edge */
    {0x000006, "AWAY", 0, -30000, 800, 0, 0}, /* outside the view */
};
#define N (sizeof TRAFFIC / sizeof TRAFFIC[0])

static unsigned char buf[3 + N * AC_RECORD_SIZE];
static traffic_t t;

static unsigned short payload(short sas_y, short edge_x)
{
    unsigned short i;
    buf[0] = N; buf[1] = 0; buf[2] = 0;
    for (i = 0; i < N; i++) {
        unsigned char *r = buf + 3 + i * AC_RECORD_SIZE;
        const struct ac *a = &TRAFFIC[i];
        short x = i == 4 ? edge_x : a->x, y = i == 0 ? sas_y : a->y;
        memset(r, ' ', AC_RECORD_SIZE);
        r[0] = a->icao >> 16; r[1] = a->icao >> 8; r[2] = a->icao;
        memcpy(r + 3, a->cs, strlen(a->cs));
        r[11] = x >> 8; r[12] = x; r[13] = y >> 8; r[14] = y;
        r[15] = a->alt25 >> 8; r[16] = a->alt25;
        r[17] = a->trk; r[18] = 100; r[19] = a->flags; r[20] = 0;
        memcpy(r + 21, "B738", 4);
    }
    return 3 + N * AC_RECORD_SIZE;
}

int main(void)
{
    screen_t *s;
    mapview_t v;
    short edge_x;
    unsigned char hdr[8];
    long fh;
    char alt[6];

    t_open();
    t_check(screen_init() == 0);
    s = screen_back();
    t_check(text_init(s) == 0);
    mv_init(&v, s, 0, 0, s->width, s->height - 12, 0, 0, 20000);
    /* EDGE sits 20 px from the right edge */
    edge_x = (short)(((long)(s->width - 20 - v.px) << 16) / v.kx);

    traffic_init(&t, 3000);
    t_check(traffic_update(&t, buf, payload(-400, edge_x), 1) == (int)N);
    t_check(traffic_update(&t, buf, payload(-200, edge_x), 2) == (int)N);
    t_check(traffic_update(&t, buf, payload(0, edge_x), 3) == (int)N);

    gfx_clear(s, 0);
    t_check(ac_draw_all(&t, &v, s, 1, 0, 0, 0, 0, 0, 3) == 5);

    t_check((ac_alt_label(&t.ac[0], alt), strlen(alt) == 5 && memcmp(alt, "FL360", 5) == 0));
    t_check((ac_alt_label(&t.ac[1], alt), memcmp(alt, "3500", 5) == 0));
    t_check((ac_alt_label(&t.ac[3], alt), memcmp(alt, "GND", 4) == 0));

    dump_font();
    hdr[0] = edge_x >> 8; hdr[1] = edge_x;
    fh = Fcreate("C:\\EDGE.BIN", 0);
    Fwrite((short)fh, 2, hdr);
    Fclose((short)fh);

    screen_flip();
    t_check(dump_screen("C:\\SCREEN.BIN") == 0);

    /* The whole-country look: red dots, no labels */
    s = screen_back();
    gfx_clear(s, 0);
    t_check(ac_draw_all(&t, &v, s, 0, 1, 0, 0, 0, 0, 3) == 5);
    screen_flip();
    t_check(dump_screen("C:\\DOTS.BIN") == 0);

    /* Hover: only SAS1432's label, found by ac_at within its 5x5 square */
    s = screen_back();
    gfx_clear(s, 0);
    t_check(ac_at(&t, &v, mv_x(&v, t.ac[0].x) + 2, mv_y(&v, t.ac[0].y) - 2) == &t.ac[0]);
    t_check(ac_at(&t, &v, mv_x(&v, t.ac[0].x) + 3, mv_y(&v, t.ac[0].y)) == 0);
    t_check(ac_draw_all(&t, &v, s, 0, 0, &t.ac[0], 0, 0, 0, 3) == 5);
    /* its label, as drawn, is part of its target */
    {
        short x0, y0, x1, y1;
        t_check(ac_hover_box(&x0, &y0, &x1, &y1));
        t_check(ac_at(&t, &v, (short)((x0 + x1) / 2), (short)((y0 + y1) / 2)) == &t.ac[0]);
        t_check(ac_at(&t, &v, (short)(x1 + 30), y0) != &t.ac[0]);
    }
    screen_flip();
    t_check(dump_screen("C:\\HOVER.BIN") == 0);

    /* SAS1432 selected: alone, its path (the trail of its three positions)
     * as a line, a square around it; its departure airport south-west,
     * its destination far off the view north-east (clipped) */
    {
        static ac_path path;
        static const ac_route route = {1, -9000, -9000, 1, 30000, 25000};
        ac_path_start(&path, &t.ac[0]);
        t_check(path.n == 3 && path.xy[4] == t.ac[0].x && path.xy[5] == t.ac[0].y);
        s = screen_back();
        gfx_clear(s, 0);
        t_check(ac_draw_all(&t, &v, s, 0, 0, 0, &t.ac[0], &path, &route, 3) == 1);
        screen_flip();
        t_check(dump_screen("C:\\SELECT.BIN") == 0);
    }
    screen_exit();
    return t_done();
}
