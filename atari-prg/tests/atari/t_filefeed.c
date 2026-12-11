/* The file test feed: esp32sim.py appends frames to C:\ESP32.IN and reads
 * C:\ESP32.OUT (as on Windows, where Hatari cannot open a COM port). The
 * program must pick the file feed, get CONFIG and live traffic. */
#include "app.h"
#include "rt.h"
#include "testlib.h"

static int on_frame(app_t *a)
{
    if (a->updates >= 2 && a->config.valid) {
        t_check(a->status.link == LINK_ONLINE && a->traffic.count > 5);
        t_check(a->link.state == LK_UP);
        return 1;
    }
    return 0;
}

int main(void)
{
    static const app_opts o = {"C:\\STHLM.MAP", on_frame, 0, 0, 0, 0, 0};
    static dta_t dta;
    short i;
    t_open();
    Fsetdta(&dta);
    for (i = 0; i < 500 && Fsfirst("C:\\ESP32.IN", 0) != 0; i++) Vsync();   /* simulator started? */
    t_check(i < 500);
    t_check(app_run(&o) == 0);
    return t_done();
}
