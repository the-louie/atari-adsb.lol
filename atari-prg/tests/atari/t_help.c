/* The Help overlay (B-120) against a live esp32sim.py: Help opens it with
 * the colour legend's samples in their colours; any key closes it and
 * does nothing else (Q there does not quit); clicks are ignored while it
 * shows. Run in Low, Medium and High. */
#include "app.h"
#include "dump.h"
#include "help.h"
#include "rt.h"
#include "testlib.h"

static short step;

static long key(unsigned char ascii, unsigned char scan) { return (long)scan << 16 | ascii; }

static long get_key(app_t *a)
{
    switch (step) {
    case 0:
        if (a->updates >= 1) { step = 1; return key(0, SC_HELP); }
        break;
    case 2: step = 3; return key('x', 0x2d);    /* closes it */
    case 4: step = 5; return key(0, SC_HELP);   /* again */
    case 6: step = 7; return key('q', 0x10);    /* closes it, does not quit */
    }
    return -1;
}

/* The shown screen's colour at (x, y) */
static short front_px(short x, short y)
{
    const screen_t *s = screen_front();
    const unsigned short *w = (const unsigned short *)(s->base + (long)y * s->line_bytes) +
                              (x >> 4) * s->planes;
    short p, c = 0;
    for (p = 0; p < s->planes; p++)
        if (w[p] & (0x8000u >> (x & 15))) c |= 1 << p;
    return c;
}

static int on_frame(app_t *a)
{
    static const short colours[] = {C_AIRCRAFT, C_GROUND, C_ALERT, C_ROUTE};
    short i, x, y;
    if (step == 1 && a->in_help) {
        for (i = 0; i < 4; i++) {
            help_sample_at(screen_front(), i, &x, &y);
            t_check(front_px(x, y) == screen_pen(colours[i]));
        }
        dump_screen("C:\\HELP.BIN");
        step = 2;
    } else if (step == 3 && !a->in_help) {
        step = 4;
    } else if (step == 5 && a->in_help) {
        step = 6;
    } else if (step == 7 && !a->in_help) {
        return 1;   /* Q only closed the overlay: the app is still running */
    }
    return 0;
}

int main(void)
{
    static const app_opts o = {"C:\\STHLM.MAP", on_frame, 0, get_key, 0, 0, 0};
    t_open();
    t_check(app_run(&o) == 0);
    t_check(step == 7);
    return t_done();
}
