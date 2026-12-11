/* Mouse navigation with SWEDEN.MAP (the default at start, with another
 * map beside it), clicks scripted through app_opts.get_mouse:
 * - double left on ARN's marker: straight to Z5/6 (50 km) centred on it,
 *   then single right clicks out to 320 km;
 * - hovering an aircraft labels it, a single left click selects it (the
 *   view stays), a click on the details' X closes them;
 * - a single left click on open map re-centres there at the same zoom;
 * - single right clicks step out (500 km, then the whole country);
 * - on the whole country a single left click on an aircraft dot
 *   re-centres there rather than selecting it; a double right click goes
 *   back to the whole map;
 * - a single left click on ARN shows only its traffic (CMD_FILTER), a
 *   second one all again;
 * - a double click on ARN from the whole map: Z5/6 again; another: 25 km.
 * The ESP32 (t_click.setup: esp32sim in area mode) follows each view: its
 * CONFIG must report the view's centre. Every new view is announced on
 * the shown screen before it is drawn (on_busy). */
#include "acdraw.h"
#include "app.h"
#include "dump.h"
#include "mapfile.h"
#include "panel.h"
#include "rt.h"
#include "testlib.h"

static short step, phase, mx, my, want_x, want_y, arn_x, arn_y, krn_x, krn_y;
static short act_button, act_double;   /* the click being scripted */

static long get_key(app_t *a)
{
    return a->in_offer ? 0x0001001bL : -1;   /* Esc, should the ESP32 be slow */
}

/* Script a click at (mx, my): moved there first, then one press (and
 * release) or two; step++ when done */
static void click(short button, short dbl)
{
    act_button = button;
    act_double = dbl;
    phase = 0;
    step++;
}

static long hz200(void) { return *(volatile long *)0x4ba; }

/* Presses go to mouse.c's queue as the interrupt would put them: a
 * double click's second press 0.1 s after the first */
static void get_mouse(app_t *a, mouse_t *m)
{
    (void)a;
    m->x = mx;
    m->y = my;
    m->buttons = 0;
    if (!act_button) return;
    if (++phase == 3) {
        unsigned long t = (unsigned long)Supexec(hz200);
        mouse_push(act_button, mx, my, t);
        if (act_double) mouse_push(act_button, mx, my, t + 20);
    }
    if (phase > 3) {
        act_button = 0;
        step++;
    }
}

static int near(long a, long b, long tol) { return a - b <= tol && b - a <= tol; }

/* The ESP32 reports the area the Atari asked for */
static int esp_follows(const app_t *a)
{
    return a->config.valid && a->config.lat6 == a->area_lat6 && a->config.lon6 == a->area_lon6 &&
           a->config.area_km == a->area_km;
}

/* The shown screen's colour at (x, y) */
static short front_px(short x, short y)
{
    const screen_t *s = screen_front();
    const unsigned short *w = (const unsigned short *)(s->base + (long)y * s->line_bytes) +
                              (x >> 4) * s->planes;
    short p, c = 0;
    for (p = 0; p < s->planes; p++)
        if (w[p] & (0x8000u >> (x & 15))) c |= 1 << p;
    return c;
}

static short busy_in, busy_out;

static void on_busy(app_t *a)
{
    if (a->busy_x1 > a->busy_x0) {
        short c = screen_pen(C_LABEL);
        t_check(front_px(a->busy_x0, a->busy_y0) == c && front_px(a->busy_x1, a->busy_y1) == c);
        if (!busy_in++) dump_screen("C:\\BUSY.BIN");
    } else {
        busy_out++;
    }
}

/* An aircraft away from the edges and from airports, or 0 */
static const aircraft_t *pick(const app_t *a, const mapview_t *v)
{
    short i, x, y;
    for (i = 0; i < TRAFFIC_MAX; i++) {
        const aircraft_t *c = &a->traffic.ac[i];
        short px = mv_x(v, c->x), py = mv_y(v, c->y);
        if (c->icao && px > v->ax + 20 && px < v->ax + v->aw - 20 && py > 20 && py < v->ah - 20 &&
            !mv_airport_at(v, a->map, px, py, &x, &y) && ac_at(&a->traffic, v, px, py) == c)
            return c;
    }
    return 0;
}

static const aircraft_t *hover;
static unsigned long picked;
static short every;

static int on_frame(app_t *a)
{
    const mapview_t *v = a->view;
    if (step == 0) {
        if (!esp_follows(a)) return 0;   /* first the ESP32 takes the whole map */
        t_check(memcmp(a->status.place, "Sweden", 7) == 0);
        t_check(a->cx == 0 && a->cy == 0 && a->range_dam == 7800);
        mx = mv_x(v, arn_x);   /* on the marker */
        my = mv_y(v, arn_y);
        click(MOUSE_LEFT, 1);                                   /* -> 2 */
    } else if (step == 2 && a->range_dam == 500 && esp_follows(a)) {   /* Z5/6 at once */
        t_check(a->cx == arn_x && a->cy == arn_y);
        dump_screen("C:\\ARN50.BIN");
        click(MOUSE_RIGHT, 0);                                  /* -> 4: steps out, to 320 km */
    } else if (step == 4 && a->range_dam < 3200 && esp_follows(a)) {
        t_check(a->cx == arn_x && a->cy == arn_y);              /* 100, 200 km: still on ARN */
        step = 2;
        click(MOUSE_RIGHT, 0);                                  /* -> 4 again */
    } else if (step == 4 && a->range_dam == 3200 && esp_follows(a)) {
        t_check(a->cx == arn_x && a->cy == arn_y);
        /* Arlanda, within the map's placing of its marker (~600 m) */
        t_check(near(a->area_lat6, 59651900L, 5000) && near(a->area_lon6, 17918600L, 15000));
        dump_screen("C:\\ARN.BIN");
        hover = pick(a, v);
        t_check(hover != 0);
        mx = mv_x(v, hover->x) + 1;
        my = mv_y(v, hover->y) - 1;
        step = 5;
    } else if (step == 5 && a->hover) {
        t_check(a->hover == hover || ac_at(&a->traffic, v, mx, my) == a->hover);
        dump_screen("C:\\HOVER.BIN");
        picked = a->hover->icao;
        click(MOUSE_LEFT, 0);                                   /* -> 7: select */
    } else if (step == 7 && a->selected) {
        t_check(a->selected == picked && a->cx == arn_x && a->range_dam == 3200);
        if (a->route_state != 2) return 0;   /* the simulator looks its route up */
        /* Answered; codes when routes.json knows the flight */
        t_check(strlen(a->route_from) == strlen(a->route_to));
        dump_screen("C:\\SELECT.BIN");
        {   /* the X at the details' top right closes them */
            short x0, y0, x1, y1;
            panel_close_box(screen_back(), &x0, &y0, &x1, &y1);
            mx = (short)((x0 + x1) / 2);
            my = (short)((y0 + y1) / 2);
        }
        click(MOUSE_LEFT, 0);                                   /* -> 9: closed */
    } else if (step == 9 && !a->selected) {
        t_check(a->cx == arn_x && a->range_dam == 3200);
        mx = v->px + 60;
        my = v->py + 20;
        mv_unproject(v, mx, my, &want_x, &want_y);
        click(MOUSE_LEFT, 0);                                   /* -> 11: re-centre */
    } else if (step == 11 && a->cx != arn_x && esp_follows(a)) {
        t_check(a->cx == want_x && a->cy == want_y && a->range_dam == 3200);   /* same zoom */
        t_check(a->area_lat6 < 59651900L && a->area_lon6 > 17918600L);        /* south-east */
        dump_screen("C:\\MOVED.BIN");
        click(MOUSE_RIGHT, 0);                                  /* -> 13: a step out */
    } else if (step == 13 && a->range_dam == 5000 && esp_follows(a)) {
        t_check(a->cx == want_x && a->cy == want_y);
        click(MOUSE_RIGHT, 0);                                  /* -> 15: the whole map */
    } else if (step == 15 && a->range_dam == 7800 && esp_follows(a)) {
        const aircraft_t *c;
        t_check(a->cx == 0 && a->cy == 0);
        t_check(a->area_lat6 == 62200000L && a->area_lon6 == 17500000L);
        dump_screen("C:\\BACK.BIN");
        t_puts("overview frame, 5 ms ticks: ");
        t_dec((long)a->frame_ticks);
        t_puts("\r\n");
        mx = mv_x(v, krn_x);   /* over Kiruna's square: its name */
        my = mv_y(v, krn_y);
        step = 30;
        (void)c;
    } else if (step == 30 && a->hover_port[0]) {
        const aircraft_t *c;
        t_check(!memcmp(a->hover_port, "KRN Kiruna", 10));
        dump_screen("C:\\PORT.BIN");
        step = 15;   /* the next click is numbered on from here: 17 */
        c = pick(a, v);   /* a dot on the whole country: a click re-centres there */
        t_check(c != 0);
        mx = mv_x(v, c->x);
        my = mv_y(v, c->y);
        mv_unproject(v, mx, my, &want_x, &want_y);
        click(MOUSE_LEFT, 0);                                   /* -> 17 */
    } else if (step == 17 && a->cx == want_x && a->cy == want_y) {
        t_check(a->range_dam == 7800 && a->selected == 0);    /* re-centred, not selected */
        mx = v->px;
        my = v->py;
        click(MOUSE_LEFT, 1);                                   /* -> 19: a step in */
    } else if (step == 19 && a->range_dam == 5000) {
        click(MOUSE_RIGHT, 1);                                  /* -> 21: double right */
    } else if (step == 21 && a->range_dam == 7800 && a->cx == 0 && a->cy == 0) {
        every = a->traffic.count;
        mx = mv_x(v, arn_x);
        my = mv_y(v, arn_y);
        click(MOUSE_LEFT, 0);                                   /* -> 23: ARN's traffic */
    } else if (step == 23 && a->cx == arn_x && !memcmp(a->status.msg, "Showing ARN only", 17)) {
        t_check(!memcmp(a->filter, "ARN", 4) && a->range_dam == 7800);
        if (a->traffic.count == 0) return 0;   /* the next update: ARN's alone */
        t_check(a->traffic.count < every);
        t_puts("ARN filter: ");
        t_dec(a->traffic.count);
        t_puts(" of ");
        t_dec(every);
        t_puts("\r\n");
        dump_screen("C:\\FILTER.BIN");
        mx = mv_x(v, arn_x);
        my = mv_y(v, arn_y);
        click(MOUSE_LEFT, 0);                                   /* -> 25: all again */
    } else if (step == 25 && !memcmp(a->status.msg, "Showing all aircraft", 21)) {
        t_check(a->filter[0] == 0);
        mx = mv_x(v, arn_x);   /* the whole map again: a double click on ARN */
        my = mv_y(v, arn_y);
        click(MOUSE_LEFT, 1);                                   /* -> 27 */
    } else if (step == 27 && a->range_dam == 500) {
        t_check(a->cx == arn_x && a->cy == arn_y);              /* Z5/6, centred */
        mx = mv_x(v, arn_x);
        my = mv_y(v, arn_y);
        click(MOUSE_LEFT, 1);                                   /* -> 29: that close, a step in */
    } else if (step == 29 && a->range_dam == 250) {
        t_check(a->cx == arn_x && a->cy == arn_y);
        step = 40;
        return 1;
    }
    return 0;
}

int main(void)
{
    static const app_opts o = {0, on_frame, 0, get_key, 0, get_mouse, on_busy};
    map_t m;
    unsigned short i, k;
    t_open();
    /* ARN's position from the map itself */
    t_check(map_load("C:\\SWEDEN.MAP", &m) == MAP_OK);
    for (i = 0; i < m.nsect; i++)
        if (m.sect[i].kind == MS_POINTS) {
            const unsigned char *q = m.sect[i].data;
            for (k = 0; k < m.sect[i].count; k++, q += 6 + q[1] + (q[1] & 1))
                if (q[1] > 3 && !memcmp(q + 6, "ARN ", 4)) {
                    arn_x = ((const short *)q)[1];
                    arn_y = ((const short *)q)[2];
                } else if (q[1] > 3 && !memcmp(q + 6, "KRN ", 4)) {
                    krn_x = ((const short *)q)[1];
                    krn_y = ((const short *)q)[2];
                }
        }
    map_free(&m);
    t_check(arn_x != 0);
    t_check(app_run(&o) == 0);
    t_check(step == 40);
    t_check(busy_in >= 3 && busy_out >= 2);   /* in: ARN (Z5/6), the centre, ARN again; out: to 320 km, ... */
    return t_done();
}
