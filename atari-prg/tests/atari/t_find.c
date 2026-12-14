/* Find an aircraft (B-119) against esp32sim.py: / opens the box; a text
 * nothing matches keeps it open with "No aircraft matches"; Esc closes it
 * and does not quit; / plus three letters of a fixture callsign selects an
 * aircraft whose callsign or registration contains them, and the panel
 * keeps showing it on the next frames. */
#include "app.h"
#include "dump.h"
#include "rt.h"
#include "testlib.h"

static short step, qn, qi;
static long queue[16];
static char part[4];
static unsigned long found;

static long key(unsigned char ascii, unsigned char scan) { return (long)scan << 16 | ascii; }

static void type(const char *s)
{
    while (*s) queue[qn++] = key((unsigned char)*s++, 0);
}

static long get_key(app_t *a)
{
    short i;
    if (qi < qn) return queue[qi++];
    if (step == 0 && a->updates >= 1) {
        for (i = 0; i < TRAFFIC_MAX; i++) {   /* three letters from inside a callsign */
            const char *c = a->traffic.ac[i].callsign;
            if (a->traffic.ac[i].icao && strlen(c) >= 5) {
                memcpy(part, c + 1, 3);
                part[3] = 0;
                break;
            }
        }
        t_check(part[0] != 0);
        qn = qi = 0;
        queue[qn++] = key('/', 0x35);
        type("qqq");
        queue[qn++] = key(KEY_ENTER, 0x1c);
        step = 1;
    } else if (step == 2) {
        qn = qi = 0;
        queue[qn++] = key(KEY_ESC, 1);
        step = 3;
    } else if (step == 4) {
        qn = qi = 0;
        queue[qn++] = key('/', 0x35);
        type(part);
        queue[qn++] = key(KEY_ENTER, 0x1c);
        step = 5;
    }
    return -1;
}

static int has(const char *s, const char *t)
{
    for (; *s; s++) {
        short k;
        for (k = 0; t[k] && s[k] && (s[k] | 32) == (t[k] | 32); k++) {}
        if (!t[k]) return 1;
    }
    return 0;
}

static int on_frame(app_t *a)
{
    static short frames;
    short i;
    if (step == 1 && a->in_find == 2 && qi == qn) {
        dump_screen("C:\\NOMATCH.BIN");
        step = 2;
    } else if (step == 3 && !a->in_find) {
        step = 4;
    } else if (step == 5 && !a->in_find && a->selected) {
        for (i = 0; i < TRAFFIC_MAX; i++)
            if (a->traffic.ac[i].icao == a->selected)
                t_check(has(a->traffic.ac[i].callsign, part) || has(a->traffic.ac[i].reg, part));
        found = a->selected;
        step = 6;
    } else if (step == 6 && ++frames == 2) {   /* still selected: the panel shows it */
        t_check(a->selected == found);
        dump_screen("C:\\FOUND.BIN");
        return 1;
    }
    return 0;
}

int main(void)
{
    static const app_opts o = {"C:\\STHLM.MAP", on_frame, 0, get_key, 0, 0, 0};
    t_open();
    t_check(app_run(&o) == 0);
    t_check(step == 6);
    t_puts("found by ");
    t_puts(part);
    t_puts("\r\n");
    return t_done();
}
