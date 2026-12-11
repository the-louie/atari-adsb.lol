/* The Windows set-up: SWEDEN.MAP over the file feed (ESP32.IN/OUT) with
 * esp32sim in area mode over the Sweden fixture. The program must show
 * who it is at start, set the area, and get v2 traffic. */
#include "app.h"
#include "rt.h"
#include "testlib.h"

static short frames;

static int on_frame(app_t *a)
{
    if (++frames == 1)   /* "ADSB 0.17, Test feed ESP32.IN, protocol 3" */
        t_check(memcmp(a->status.msg, "ADSB " ADSB_VERSION, 5 + sizeof ADSB_VERSION - 1) == 0);
    if (a->v2 && a->traffic.count > 5) {
        t_check(a->foreign_frames == 0 && a->bad_frames == 0);
        return 1;
    }
    return frames > 300;
}

int main(void)
{
    static const app_opts o = {"C:\\SWEDEN.MAP", on_frame, 0, 0, 0, 0, 0};
    static dta_t dta;
    short i;
    t_open();
    Fsetdta(&dta);
    for (i = 0; i < 5000 && Fsfirst("C:\\ESP32.IN", 0) != 0; i++) Vsync();   /* simulator started? */
    t_check(i < 5000);   /* VBLs: fast-forward makes 500 only ~0.5 s of real time */
    t_check(app_run(&o) == 0);
    t_check(frames <= 300);
    return t_done();
}
