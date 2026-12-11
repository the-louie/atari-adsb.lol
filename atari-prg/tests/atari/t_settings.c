/* Settings against a live esp32sim.py: S shows what CONFIG said; Forget
 * (confirmed) sends CMD_FORGET, the no-wifi CONFIG reopens WiFi setup,
 * and Esc leaves it with the status on NO WIFI. */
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
        if (a->updates >= 1 && a->config.valid) { step = 1; return key('s', 0x1f); }
        break;
    case 2: step = 3; return key(0, SC_LEFT);          /* Close -> Forget */
    case 3: step = 4; return key(KEY_ENTER, 0x1c);     /* asks to confirm */
    case 5: step = 6; return key(KEY_ENTER, 0x1c);     /* confirmed */
    case 6:
        if (a->in_setup && a->setup.state == SU_LIST) { step = 7; return key(KEY_ESC, 1); }
        break;
    }
    return -1;
}

static int on_frame(app_t *a)
{
    if (step == 1 && a->in_settings) {
        t_check(a->config.state == 2 && memcmp(a->config.ssid, "Hemma", 6) == 0);
        t_check(a->config.ip[0] == 192 && a->config.range_dam == 20000);
        dump_screen("C:\\SETTINGS.BIN");
        step = 2;
    } else if (step == 4 && a->settings.confirm) {
        dump_screen("C:\\CONFIRM.BIN");
        step = 5;
    } else if (step == 7 && !a->in_setup) {
        t_check(a->setup_declined && a->status.link == LINK_NOWIFI);
        t_check(a->config.state == 0 && a->config.ssid[0] == 0);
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
