/* The link counters (B-118) against esp32sim.py started with --bad-crc 4:
 * its fourth frame arrives with a broken CRC. D opens the box once the
 * receiver counted it: one CRC error, frames counted, the last update's
 * number and part. Esc closes it and does not quit; D toggles it. */
#include "app.h"
#include "dump.h"
#include "rt.h"
#include "testlib.h"

static short step;

static long key(unsigned char ascii, unsigned char scan) { return (long)scan << 16 | ascii; }

static long get_key(app_t *a)
{
    switch (step) {
    case 0:
        if (a->updates >= 2 && a->rx->crc_errors) { step = 1; return key('d', 0x20); }
        break;
    case 2: step = 3; return key(KEY_ESC, 1);   /* closes it, does not quit */
    case 4: step = 5; return key('D', 0x20);    /* opens again */
    case 6: step = 7; return key('d', 0x20);    /* ...and closes */
    }
    return -1;
}

static int on_frame(app_t *a)
{
    if (step == 1 && a->in_diag) {
        t_check(a->rx->crc_errors == 1);
        t_check(a->frames > 2 && a->traffic.parts >= 1 && a->traffic.part < a->traffic.parts);
        t_puts("frames ");
        t_dec((long)a->frames);
        t_puts(", skipped ");
        t_dec((long)a->rx->skipped);
        t_puts("\r\n");
        dump_screen("C:\\DIAG.BIN");
        step = 2;
    } else if (step == 3 && !a->in_diag) {
        step = 4;
    } else if (step == 5 && a->in_diag) {
        step = 6;
    } else if (step == 7 && !a->in_diag) {
        return 1;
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
