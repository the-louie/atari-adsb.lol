/* Follow (B-117) against esp32sim.py with --time-scale 10 (the recorded
 * aircraft fly ten times faster): two steps in, / selects the fastest
 * airborne aircraft by its callsign, F follows it. On every frame it stays
 * on the view; the view re-centres on it only when it comes within a
 * quarter of the view from an edge, so never on two updates in a row,
 * and each re-centring puts it near the middle. After three re-centrings
 * Esc ends following without quitting. */
#include "app.h"
#include "dump.h"
#include "rt.h"
#include "testlib.h"

static short step, qn, qi;
static long queue[24];
static unsigned long target, moves, move_update;

static long key(unsigned char ascii, unsigned char scan) { return (long)scan << 16 | ascii; }

static long get_key(app_t *a)
{
    short i, best = -1;
    if (qi < qn) return queue[qi++];
    if (step == 0 && a->updates >= 1) {
        for (i = 0; i < TRAFFIC_MAX; i++) {
            const aircraft_t *c = &a->traffic.ac[i];
            if (c->icao && c->callsign[0] && !(c->flags & AF_GROUND) &&
                (best < 0 || c->gs > a->traffic.ac[best].gs))
                best = i;
        }
        t_check(best >= 0);
        target = a->traffic.ac[best].icao;
        queue[qn++] = key('+', 0x1b);
        queue[qn++] = key('+', 0x1b);
        queue[qn++] = key('/', 0x35);
        for (i = 0; a->traffic.ac[best].callsign[i]; i++) queue[qn++] = key((unsigned char)a->traffic.ac[best].callsign[i], 0);
        queue[qn++] = key(KEY_ENTER, 0x1c);
        queue[qn++] = key('f', 0x21);
        step = 1;
    } else if (step == 2) {
        queue[qn++] = key(KEY_ESC, 1);
        step = 3;
    }
    return -1;
}

static int on_frame(app_t *a)
{
    const mapview_t *v = a->view;
    short i, px = 0, py = 0;
    const aircraft_t *c = 0;
    for (i = 0; i < TRAFFIC_MAX; i++)
        if (a->traffic.ac[i].icao == target) c = &a->traffic.ac[i];
    if (step == 1 && a->follow) {
        t_check(c && a->selected == target);
        if (!c) return 1;
        px = mv_x(v, c->x);
        py = mv_y(v, c->y);
        t_check(px >= v->ax && px < v->ax + v->aw && py >= v->ay && py < v->ay + v->ah);   /* in sight */
        if (a->follow_moves != moves) {
            short dx = px - (v->ax + v->aw / 2), dy = py - (v->ay + v->ah / 2);
            t_check(a->follow_moves == moves + 1);
            t_check(!moves || a->updates >= move_update + 2);   /* never two updates running */
            t_check(dx < v->aw / 8 && -dx < v->aw / 8 && dy < v->ah / 8 && -dy < v->ah / 8);
            moves = a->follow_moves;
            move_update = a->updates;
            if (moves == 1) dump_screen("C:\\FOLLOW.BIN");
            t_puts("re-centred at update ");
            t_dec((long)a->updates);
            t_puts("\r\n");
        }
        if (moves >= 3) step = 2;
    } else if (step == 3 && !a->follow) {
        return 1;   /* Esc ended following; the app still runs */
    }
    return 0;
}

int main(void)
{
    static const app_opts o = {"C:\\STHLM.MAP", on_frame, 0, get_key, 0, 0, 0};
    t_open();
    t_check(app_run(&o) == 0);
    t_check(step == 3 && moves >= 3);
    return t_done();
}
