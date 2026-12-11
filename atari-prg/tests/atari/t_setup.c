/* WiFi setup end to end: esp32sim.py starts with no network, so CONFIG
 * says no-wifi and the dialog opens by itself. Scripted keys pick
 * "Hemma", try a wrong password (error, back to the list), then the right
 * one ("hunter22"), and the program returns to the live map. */
#include "app.h"
#include "dump.h"
#include "rt.h"
#include "testlib.h"

static short step;
static const char *typing;

static long key(unsigned char ascii, unsigned char scan) { return (long)scan << 16 | ascii; }

static long get_key(app_t *a)
{
    const setup_t *s = &a->setup;
    if (typing) {
        if (*typing) return key((unsigned char)*typing++, 0);
        typing = 0;
        return key(KEY_ENTER, 0x1c);
    }
    switch (step) {
    case 1: /* list shown and dumped: take the first (strongest) network */
        if (a->in_setup && s->state == SU_LIST) { step = 2; return key(KEY_ENTER, 0x1c); }
        break;
    case 2:
        if (s->state == SU_PASSWORD) { step = 3; typing = "wrongpass"; return -1; }
        break;
    case 4: /* error shown and dumped */
        if (s->state == SU_RESULT) { step = 5; return key(' ', 0x39); }
        break;
    case 5:
        if (s->state == SU_LIST) { step = 6; return key(KEY_ENTER, 0x1c); }
        break;
    case 6:
        if (s->state == SU_PASSWORD) { step = 7; typing = "hunter2"; return -1; }
        break;
    case 7: /* seven characters typed; dump the field, then the last one */
        break;
    case 9: /* success shown and dumped */
        if (s->state == SU_RESULT) { step = 10; return key(' ', 0x39); }
        break;
    }
    return -1;
}

static int on_frame(app_t *a)
{
    const setup_t *s = &a->setup;
    if (step == 0 && a->in_setup && s->state == SU_LIST) {
        t_check(s->list.count == 5 && memcmp(s->nets[0].ssid, "Hemma", 6) == 0);
        dump_screen("C:\\LIST.BIN");
        step = 1;
    } else if (step == 3 && s->state == SU_RESULT) {
        t_check(!s->ok && memcmp(s->message, "ERR: 31 Wrong password", 23) == 0);
        dump_screen("C:\\BADPW.BIN");
        step = 4;
    } else if (step == 7 && !typing && s->state == SU_PASSWORD && s->pass.len == 7) {
        t_check(s->pass.masked);
        dump_screen("C:\\PASS.BIN");
        typing = "2";
        step = 8;
    } else if (step == 8 && s->state == SU_RESULT) {
        t_check(s->ok && memcmp(s->message, "Connected. Address 192.168.1.42", 32) == 0);
        dump_screen("C:\\OK.BIN");
        step = 9;
    } else if (step == 10 && !a->in_setup && a->updates >= 1 && a->status.link == LINK_ONLINE) {
        t_check(!a->setup_declined);
        dump_screen("C:\\MAP.BIN");
        return 1;
    }
    return 0;
}

int main(void)
{
    static const app_opts o = {"C:\\STHLM.MAP", on_frame, 0, get_key, 0, 0, 0};
    t_open();
    t_check(app_run(&o) == 0);
    t_check(step == 10);
    return t_done();
}
