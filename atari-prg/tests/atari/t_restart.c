/* A feed that restarts in mid-session (the Pi's flightradar, or an ESP32
 * after a reset) goes back to its start-up area and sends HELLO. The
 * program must ask for its CONFIG and send its own area again without the
 * user zooming or panning (atari-adsb backlog B-113). The simulator
 * restarts 40 s after it starts (t_restart.setup). */
#include "app.h"
#include "rt.h"
#include "testlib.h"

static short step;
static unsigned short synced_km;
static unsigned long hello_at;   /* for a debugger */

static void on_rx(app_t *a, unsigned char type, const unsigned char *p, unsigned short len,
                  unsigned long t)
{
    (void)a;
    (void)p;
    (void)len;
    if (type == F_HELLO && step == 1) {
        step = 2;
        hello_at = t;
    } else if (type == F_CONFIG && step == 2) {
        step = 3;   /* a CONFIG after the HELLO: the program asked */
    }
}

static int on_tick(app_t *a)
{
    if (step == 0 && a->config.valid && a->config.area_km && a->config.lat6 == 59329300L
        && a->status.msg[0] == 0) {
        synced_km = a->config.area_km;   /* our area is in place */
        step = 1;
    } else if (step == 3 && a->config.valid && a->config.area_km == synced_km
               && a->config.lat6 == 59329300L) {
        t_check(a->updates > 0);
        step = 4;
        return 1;
    }
    return 0;
}

int main(void)
{
    static const app_opts o = {"C:\\STHLM.MAP", 0, on_tick, 0, on_rx, 0, 0};
    t_open();
    t_check(app_run(&o) == 0);
    t_check(step == 4);
    return t_done();
}
