/* The Atari is in charge of what the ESP32 tracks. The test moves the
 * simulator's area to Gothenburg behind the program's back; the program
 * must notice from CONFIG and send its own area (Stockholm, sized to the
 * view) back with CMD_SETAREA, without asking, and end with no warning. */
#include "app.h"
#include "rt.h"
#include "testlib.h"

static short step, saw_gbg;

static void on_rx(app_t *a, unsigned char type, const unsigned char *p, unsigned short len,
                  unsigned long t)
{
    (void)a;
    (void)t;
    if (type == F_CONFIG && len >= 5 && rd32s(p + 1) == 57708870L) saw_gbg = 1;
}

static int on_tick(app_t *a)
{
    static const unsigned char gbg[] = {0x03, 0x70, 0x91, 0x46, 0x00, 0xb6, 0xb7, 0xa0, 0x00, 0x96};
    if (step == 0 && a->config.valid && a->config.lat6 == 59329300L) {
        app_send(CMD_SETAREA, gbg, sizeof gbg);   /* Gothenburg, 150 km */
        step = 1;
    } else if (step == 1 && saw_gbg && a->config.lat6 == 59329300L) {
        t_check(a->config.lon6 == 18068600L && a->config.area_km > 150);
        t_check(!a->in_offer && a->status.msg[0] == 0);   /* no question, no warning */
        step = 2;
        return 1;
    }
    return 0;
}

int main(void)
{
    static const app_opts o = {"C:\\STHLM.MAP", 0, on_tick, 0, on_rx, 0, 0};
    t_open();
    t_check(app_run(&o) == 0);
    t_check(step == 2);
    return t_done();
}
