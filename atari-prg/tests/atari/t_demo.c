/* Demo mode with nothing on the serial port: after the three unanswered
 * hellos the "No ESP32 found" popup appears; Enter picks Demo; then 3-7
 * DEMO aircraft move across the map. Screens are dumped for t_demo.check. */
#include "app.h"
#include "dump.h"
#include "rt.h"
#include "testlib.h"

static long hz200(void) { return *(volatile long *)0x4ba; }
static short step;
static long t_demo;
static short x0[DEMO_MAX], y0[DEMO_MAX];

static long get_key(app_t *a)
{
    if (step == 1 && a->in_offer) {
        step = 2;
        return 0x001c000dL;   /* Enter: Demo is the default */
    }
    return -1;
}

static int on_frame(app_t *a)
{
    short i, moved = 0;
    if (step == 0 && a->in_offer) {
        t_check(a->link.state == LK_OFFLINE && a->link.hellos == 3);
        dump_screen("C:\\OFFER.BIN");
        step = 1;
    } else if (step == 2 && a->demo) {
        t_check(!a->in_offer && a->status.link == LINK_DEMO);
        t_check(a->demo_state.count >= DEMO_MIN && a->demo_state.count <= DEMO_MAX);
        t_demo = Supexec(hz200);
        step = 3;
    } else if (step == 3 && Supexec(hz200) - t_demo > 200L * 20 && a->traffic.count) {
        for (i = 0; i < TRAFFIC_MAX; i++)
            if (a->traffic.ac[i].icao) {
                t_check(memcmp(a->traffic.ac[i].callsign, "DEMO", 4) == 0);
                x0[a->traffic.ac[i].callsign[4] - '1'] = a->traffic.ac[i].x;
                y0[a->traffic.ac[i].callsign[4] - '1'] = a->traffic.ac[i].y;
            }
        t_check(a->traffic.count == a->demo_state.count);
        dump_screen("C:\\DEMO1.BIN");
        step = 4;
    } else if (step == 4 && Supexec(hz200) - t_demo > 200L * 30) {
        for (i = 0; i < TRAFFIC_MAX; i++)
            if (a->traffic.ac[i].icao) {
                short k = a->traffic.ac[i].callsign[4] - '1';
                if (a->traffic.ac[i].x != x0[k] || a->traffic.ac[i].y != y0[k]) moved++;
            }
        t_check(moved == a->demo_state.count);
        t_check(a->link.state == LK_OFFLINE);   /* still asking for an ESP32 */
        dump_screen("C:\\DEMO2.BIN");
        return 1;
    }
    return 0;
}

int main(void)
{
    static const app_opts o = {"C:\\STHLM.MAP", on_frame, 0, get_key, 0, 0, 0};
    t_open();
    t_check(app_run(&o) == 0);
    t_check(step == 4);
    return t_done();
}
