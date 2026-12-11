/* The UI's costs at 8 MHz in ST Low, over the simulator's Sweden traffic
 * (t_speed.setup: esp32sim in area mode). Prints "speed <what> <ticks>"
 * lines (5 ms ticks) for the optimisation work (B-80); fails only if the
 * run does not get through its steps. */
#include "acdraw.h"
#include "app.h"
#include "mapfile.h"
#include "rt.h"
#include "testlib.h"

static long hz200(void) { return *(volatile long *)0x4ba; }
static long ticks(void) { return Supexec(hz200); }

static short step, phase, mx, my, arn_x, arn_y;
static long frames, fsum, fmax, passes, psum, rxmax, panmax, t_busy, t_click;

static void say(const char *what, long v)
{
    t_puts("speed ");
    t_puts(what);
    t_puts(" ");
    t_dec(v);
    t_puts("\r\n");
}

static long get_key(app_t *a) { return a->in_offer ? 0x0001001bL : -1; }

static void get_mouse(app_t *a, mouse_t *m)
{
    (void)a;
    m->x = mx;
    m->y = my;
    m->buttons = 0;
    if (step == 3 || step == 5 || step == 7) {   /* 3, 5: double clicks; 7: a single one */
        if (++phase == 3) {
            unsigned long t = (unsigned long)ticks();
            mouse_push(MOUSE_LEFT, mx, my, t);
            if (step != 7) mouse_push(MOUSE_LEFT, mx, my, t + 20);
        }
        if (phase > 3) step++;
    }
}

static void on_busy(app_t *a)
{
    (void)a;
    t_busy = ticks();
    if (step == 3 || step == 5) step++;   /* the new view is drawn in this same pass */
}

static int on_tick(app_t *a)
{
    passes++;
    psum += (long)a->prof_pass;
    if ((long)a->prof_rx > rxmax) rxmax = (long)a->prof_rx;
    return 0;
}

static void frame_stats(const app_t *a)
{
    frames++;
    fsum += (long)a->frame_ticks;
    if ((long)a->frame_ticks > fmax) fmax = (long)a->frame_ticks;
    if ((long)a->prof_panel > panmax) panmax = (long)a->prof_panel;
}

static void report(const char *where)
{
    t_puts(where);
    t_puts(":\r\n");
    say("frame-avg", frames ? fsum / frames : 0);
    say("frame-max", fmax);
    say("pass-avg", passes ? psum / passes : 0);
    say("rx-max", rxmax);
    say("panel-max", panmax);
    frames = fsum = fmax = passes = psum = rxmax = panmax = 0;
}

static int on_frame(app_t *a)
{
    const mapview_t *v = a->view;
    short i;
    frame_stats(a);
    if (step == 0 && a->updates >= 3 && a->traffic.count > 50) {   /* the Sweden view, busy */
        report("sweden");
        /* hover: onto an aircraft */
        for (i = 0; i < TRAFFIC_MAX; i++) {
            const aircraft_t *c = &a->traffic.ac[i];
            short px = mv_x(v, c->x), py = mv_y(v, c->y);
            if (c->icao && px > v->ax + 20 && px < v->ax + v->aw - 20 && py > 20 && py < v->ah - 20) {
                mx = px;
                my = py;
                break;
            }
        }
        step = 1;
    } else if (step == 1 && a->hover) {
        say("hover-frame", (long)a->frame_ticks);
        mx = mv_x(v, arn_x) + 14;   /* beside ARN: on its marker a double click goes to 50 km */
        my = mv_y(v, arn_y);
        phase = 0;
        t_click = ticks();
        step = 3;   /* double click beside ARN: a step in, 500 km */
    } else if (step == 4 && a->range_dam == 5000) {
        say("click-to-view-500", ticks() - t_busy);
        say("layer-500", (long)a->prof_layer);
        mx = v->px;   /* the view's centre: beside ARN, as the first */
        my = v->py;
        phase = 0;
        step = 5;   /* and again: 320 km */
    } else if (step == 6 && a->range_dam == 3200) {
        say("click-to-view-320", ticks() - t_busy);
        say("layer-320", (long)a->prof_layer);
        frames = fsum = fmax = passes = psum = rxmax = panmax = 0;
        step = 50;
    } else if (step == 50 && a->updates >= 6) {
        report("arlanda-320km");
        for (i = 0; i < TRAFFIC_MAX; i++) {   /* select an aircraft */
            const aircraft_t *c = &a->traffic.ac[i];
            short px = mv_x(v, c->x), py = mv_y(v, c->y);
            if (c->icao && px > v->ax + 20 && px < v->ax + v->aw - 20 && py > 20 && py < v->ah - 20) {
                mx = px;
                my = py;
                break;
            }
        }
        phase = 0;
        step = 7;
    } else if (step == 8 && a->selected) {
        say("selected-frame", (long)a->frame_ticks);
        step = 9;
        return 1;
    }
    return 0;
}

int main(void)
{
    static const app_opts o = {"C:\\SWEDEN.MAP", on_frame, on_tick, get_key, 0, get_mouse, on_busy};
    map_t m;
    unsigned short i, k;
    t_open();
    t_check(map_load("C:\\SWEDEN.MAP", &m) == MAP_OK);
    for (i = 0; i < m.nsect; i++)
        if (m.sect[i].kind == MS_POINTS) {
            const unsigned char *q = m.sect[i].data;
            for (k = 0; k < m.sect[i].count; k++, q += 6 + q[1] + (q[1] & 1))
                if (q[1] > 3 && !memcmp(q + 6, "ARN ", 4)) {
                    arn_x = ((const short *)q)[1];
                    arn_y = ((const short *)q)[2];
                }
        }
    map_free(&m);
    t_check(app_run(&o) == 0);
    t_check(step == 9);
    return t_done();
}
