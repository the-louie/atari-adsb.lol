/* An ESP32 (or esp32sim) from an older build: its frames carry protocol
 * 1. The program must not act on them and must say so on the status
 * line. t_foreign.setup writes such frames to ESP32.IN. */
#include "app.h"
#include "rt.h"
#include "testlib.h"

static long get_key(app_t *a)
{
    return a->in_offer ? 0x0001001bL : -1;   /* Esc */
}

static int on_frame(app_t *a)
{
    if (!a->foreign_frames) return 0;
    t_check(memcmp(a->status.msg, "ERR: 02 ESP32 speaks protocol 1, ADSB.PRG 3: update one", 56) == 0);
    t_check(!a->config.valid && a->traffic.count == 0);   /* nothing of it was applied */
    return 1;
}

int main(void)
{
    static const app_opts o = {"C:\\STHLM.MAP", on_frame, 0, get_key, 0, 0, 0};
    static dta_t dta;
    short i;
    t_open();
    Fsetdta(&dta);
    for (i = 0; i < 5000 && Fsfirst("C:\\ESP32.IN", 0) != 0; i++) Vsync();
    t_check(i < 5000);   /* VBLs: fast-forward makes 500 only ~0.5 s of real time */
    t_check(app_run(&o) == 0);
    return t_done();
}
