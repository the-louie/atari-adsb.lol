#include "app.h"
#include "help.h"

#include "acdraw.h"
#include "demo.h"
#include "filelink.h"
#include "gem.h"
#include "gfx.h"
#include "mapdl.h"
#include "mapfile.h"
#include "mapview.h"
#include "mouse.h"
#include "panel.h"
#include "proto.h"
#include "rt.h"
#include "screen.h"
#include "serial.h"
#include "text.h"
#include "tos.h"
#include "zoom.h"

#define TICKS_PER_S 200
#define STALE_TICKS (30L * TICKS_PER_S)   /* drop aircraft unseen for 30 s */

static app_t app;
static int use_file;   /* test feed through ESP32.IN/OUT instead of a serial port */

static int link_read(unsigned char *buf, int max)
{
    return use_file ? filelink_read(buf, max) : serial_read(buf, max);
}

static void link_write(const unsigned char *buf, int n)
{
    if (use_file) filelink_write(buf, n);
    else serial_write(buf, n);
}

static map_t map;
/* A map from the ESP32 (mapdl.c): downloaded when there is no .MAP next
 * to the program and no copy of the ESP32's in MAPS\ */
static mapdl_t dl;
static int booted;   /* remote_map found the ESP32: no probing again */
static proj_t proj;   /* lat/lon -> the map's units (v2 traffic) */
static char map_path[128];
static void check_centre(void);
static void got_route(const unsigned char *p, unsigned short len);
static mapview_t view;
static pparser rx;
static unsigned char tx[PROTO_HEADER + 100 + PROTO_TRAILER];
/* The map drawn once per zoom; copied under every frame. Word aligned. */
static unsigned short layer[SCREEN_BYTES / 2];


static long hz200_super(void) { return *(volatile long *)0x4ba; }
static unsigned long now(void) { return (unsigned long)Supexec(hz200_super); }

static void send(unsigned char type, const unsigned char *p, unsigned short len)
{
    pwriter w;
    pw_begin(&w, tx, type);
    pw_bytes(&w, p, len);
    link_write(tx, pw_finish(&w));
}

static void send0(unsigned char type) { send(type, 0, 0); }

void app_send(unsigned char type, const unsigned char *p, unsigned short len) { send(type, p, len); }

static void open_setup(unsigned long t)
{
    app.setup.send = send;
    setup_begin(&app.setup, t);
    app.in_setup = 1;
}

/* The first *.MAP in the current folder into path; returns how many
 * there are (0: none). */
static int find_maps(char *path)
{
    static dta_t dta;
    int n = 0;
    Fsetdta(&dta);
    if (Fsfirst("*.MAP", 0) != 0) return 0;
    memcpy(path, dta.name, sizeof dta.name);
    do n++;
    while (Fsnext() == 0);
    return n;
}

/* The map's file name without the folder, for the selector's preset */
static const char *base_name(const char *path)
{
    const char *p = path + strlen(path);
    while (p > path && p[-1] != '\\' && p[-1] != ':') p--;
    return p;
}

/* The side panel lives in the layer too, redrawn only when what it shows
 * changes: traffic updates, the aircraft count (expiry), the view */
static int panel_stale = 1;
static const aircraft_t *selected_ac;   /* this frame's app.selected */
static ac_path sel_path;                 /* ...and its path */
static unsigned long path_icao;          /* whose path sel_path is */
static ac_route sel_route;               /* ...and its airports */
static unsigned long panel_updates;
static short panel_count;

static void panel_layer(const screen_t *s, const aircraft_t *sel, unsigned long t)
{
    screen_t l = *s;
    unsigned long t0;
    if (!sel && !panel_stale && panel_updates == app.updates && panel_count == app.traffic.count) return;
    t0 = now();
    l.base = (unsigned char *)layer;
    panel_draw(&l, view.ah);
    if (sel) {   /* no route: "..." while asked, "n/a" for a registration, else "???" */
        const char *none = app.route_state == 1 ? "..." : ac_is_registration(sel->callsign) ? "n/a" : "???";
        panel_details(&l, view.ah, sel, &view, map.unit_m, t, app.route_from[0] ? app.route_from : none,
                      app.route_to[0] ? app.route_to : none);
    }
    else panel_airspace(&l, view.ah, &app.traffic, &view);
    panel_stale = sel != 0;   /* after a selection, the airspace is redrawn */
    panel_updates = app.updates;
    panel_count = app.traffic.count;
    app.prof_panel = now() - t0;
}

static void render_layer(const screen_t *s)
{
    screen_t l = *s;
    mapstyle_t st;
    l.base = (unsigned char *)layer;
    short pw = panel_width(s);
    mv_init(&view, s, pw, 0, s->width - pw, s->height - status_height(), app.cx, app.cy, app.range_dam);
    app.view = &view;
    unsigned long t0 = now();
    mv_style(s, &st);
    {   /* from zoom level 3 in: no shore band (user, 2026-09-28) */
        short levels;
        st.shores = zoom_level(app.range_dam, map.range_dam, map.unit_m, &levels) < 3;
        screen_route_slot(!st.shores);
    }
    mv_render(&view, &l, &map, &st);
    app.prof_layer = now() - t0;
    panel_stale = 1;
    app.demo_state.view = view.clip;   /* demo aircraft follow the zoom */
}

static void start_demo(unsigned long t)
{
    demo_init(&app.demo_state, &view.clip, t | 1);
    traffic_init(&app.traffic, STALE_TICKS);
    app.demo = 1;
    app.status.link = LINK_DEMO;
    memcpy(app.status.msg, "Demo traffic. Plug in the ESP32 to go live.", 44);
}

static void stop_demo(void)
{
    app.demo = 0;
    traffic_init(&app.traffic, STALE_TICKS);
    app.status.msg[0] = 0;
}

/* One second of demo: move, then feed it through the normal path */
static void demo_second(unsigned long t)
{
    unsigned char buf[3 + DEMO_MAX * AC_RECORD_SIZE];
    demo_step(&app.demo_state);
    if (traffic_update(&app.traffic, buf, demo_payload(&app.demo_state, buf), t) >= 0) app.updates++;
}

/* A two-line question with buttons, centred */
static void draw_ask(screen_t *s, const char *title, const char *l1, const char *l2,
                     const ui_buttons *b, const char *const *labels)
{
    short lh = ui_line_height(), w = s->width >= 640 ? 400 : 296, h = 7 * lh;
    short x = (s->width - w) / 2, y = (s->height - h) / 2, cy, fg = screen_pen(C_STATUS);
    cy = ui_box(s, x, y, w, h, title);
    text_draw(s, x + 8, cy + lh / 2, l1, fg, TEXT_TRANSPARENT);
    text_draw(s, x + 8, cy + lh / 2 + lh, l2, fg, TEXT_TRANSPARENT);
    ui_buttons_draw(s, x + 8, y + h - lh - 8, b, labels);
}

static void draw_offer(screen_t *s)
{
    static const char *const labels[] = {"Demo", "Keep waiting"};
    draw_ask(s, "No ESP32 found", "Nothing answered on Modem 1.", "Show demo traffic instead?",
             &app.offer, labels);
}

/* CMD_SETCENTER from the loaded map's header (range capped at the
 * ESP32's 200 km) */
/* The map's default range in decametres for v1 firmware, capped at 200 km */
static unsigned short map_range(void)
{
    long dam = (long)map.range_dam * map.unit_m / 10;
    return (unsigned short)(dam > 20000 ? 20000 : dam);
}

static void send_map_centre(void)
{
    unsigned char p[10];
    unsigned short r = map_range();
    p[0] = (unsigned char)(map.lat6 >> 24); p[1] = (unsigned char)(map.lat6 >> 16);
    p[2] = (unsigned char)(map.lat6 >> 8);  p[3] = (unsigned char)map.lat6;
    p[4] = (unsigned char)(map.lon6 >> 24); p[5] = (unsigned char)(map.lon6 >> 16);
    p[6] = (unsigned char)(map.lon6 >> 8);  p[7] = (unsigned char)map.lon6;
    p[8] = (unsigned char)(r >> 8);         p[9] = (unsigned char)r;
    send(CMD_SETCENTER, p, sizeof p);
}

/* The status line says what is wrong with the feed rather than showing
 * nothing: a frame in another protocol version (an older or newer ESP32
 * or esp32sim), or traffic this program cannot read */
static void foreign(unsigned char version)
{
    char *q = app.status.msg;
    memcpy(q, "ERR: 02 ESP32 speaks protocol ", 30);
    q += 30;
    q += fmt_uint(q, version, 1);
    memcpy(q, ", ADSB.PRG ", 11);
    q += 11;
    q += fmt_uint(q, PROTO_VERSION, 1);
    memcpy(q, ": update one", 13);
    app.foreign_frames++;
}

static void bad_frame(const char *what, unsigned short len)
{
    char *q = app.status.msg;
    unsigned short n = (unsigned short)strlen(what);
    memcpy(q, "ERR: 03 Unreadable ", 19);
    q += 19;
    memcpy(q, what, n);
    q += n;
    memcpy(q, " frame, ", 8);
    q += 8;
    q += fmt_uint(q, len, 1);
    memcpy(q, " bytes", 7);
    app.bad_frames++;
}

/* The link rate (PROTOCOL.md CMD_SETBAUD): once the ESP32 answers on
 * Modem 2, ask for BAUD_FAST; switch when it agrees, and keep it once CONFIG
 * answers a HELLO at the new rate. Back to 19200 when garbage arrives
 * instead (4 KB without a frame: the ESP32 did not follow, or restarted
 * at 19200) or
 * nothing at all for 2 minutes; ask again at the next CONFIG unless the switch
 * itself failed. Garbage and silence rather than a short timer: emulated
 * time runs ahead of the simulator's, and the ESP32 has its own 2 s rule. */
enum { BD_IDLE, BD_ASKED, BD_SWITCHED, BD_DONE };
#define BAUD_FAST 57600L   /* 115200 loses a byte in ~400 in Hatari (no SCC FIFO there): B-109 */
#define BAUD_SILENT (120L * TICKS_PER_S)   /* a wide update alone can take ~50 s */
#define BAUD_JUNK 4096   /* bytes: more than a frame cut short by the switch (up to 2 KB) */

static unsigned long baud_mark;   /* rx.skipped when the rate last changed or a frame came */

/* A fresh parser: its skipped count starts again, and so does the mark */
static void rx_reset(void)
{
    pp_init(&rx, TICKS_PER_S / 2);
    baud_mark = 0;
}

static void baud_to(long rate)
{
    serial_set_rate(rate);
    app.baud = rate;
}

static void baud_on_config(unsigned long t)
{
    if (app.baud_state == BD_SWITCHED) {
        app.baud_state = BD_DONE;   /* confirmed */
    } else if (app.baud_state == BD_IDLE && !use_file && app.port == SERIAL_MODEM2) {
        unsigned char p[4];
        p[0] = (unsigned char)(BAUD_FAST >> 24); p[1] = (unsigned char)(BAUD_FAST >> 16);
        p[2] = (unsigned char)(BAUD_FAST >> 8);  p[3] = (unsigned char)BAUD_FAST;
        send(CMD_SETBAUD, p, sizeof p);
        app.baud_state = BD_ASKED;
        app.baud_due = t + BAUD_SILENT;
    }
}

static void baud_on_answer(const unsigned char *p, unsigned short len, unsigned long t)
{
    if (app.baud_state != BD_ASKED) return;
    if (len >= 4 && (long)rd32(p) == BAUD_FAST && serial_set_rate(BAUD_FAST) == 0) {
        app.baud = BAUD_FAST;
        app.baud_state = BD_SWITCHED;
        app.last_rx = t;
        baud_mark = rx.skipped;
        send0(CMD_HELLO);
    } else {
        app.baud_state = BD_DONE;   /* refused: 19200 it is */
    }
}

static void baud_poll(unsigned long t)
{
    int lost;
    if (app.baud_state == BD_ASKED && (long)(t - app.baud_due) > 0) {
        app.baud_state = BD_DONE;   /* older firmware: no BAUD frame */
        return;
    }
    if (app.baud == 19200) return;
    lost = rx.skipped - baud_mark >= BAUD_JUNK || (long)(t - app.last_rx) > BAUD_SILENT;
    if (!lost) return;
    baud_to(19200);
    app.baud_state = app.baud_state == BD_SWITCHED ? BD_DONE : BD_IDLE;   /* never confirmed: stay */
    rx_reset();
    send0(CMD_HELLO);
}

static void handle(unsigned char type, const unsigned char *p, unsigned short len, unsigned long t)
{
    if (type == F_MAPLIST || type == F_MAPDATA) {   /* the map still coming in */
        mapdl_frame(&dl, type, p, len, t);
        return;
    }
    if (app.opts->on_rx) app.opts->on_rx(&app, type, p, len, t);
    /* Only CONFIG, the reply to CMD_HELLO, ends the probing: an ESP32
     * that is already streaming traffic must still be asked for it. */
    if (type == F_BAUD) baud_on_answer(p, len, t);
    if (type == F_CONFIG) {
        baud_on_config(t);
        link_heard(&app.link);
        app.in_offer = 0;
        if (app.demo) stop_demo();   /* the real thing is here */
    }
    if (app.demo && (type == F_AIRCRAFT || type == F_AIRCRAFT2)) return;   /* no mixing */
    switch (type) {
    case F_AIRCRAFT:
        if (traffic_update(&app.traffic, p, len, t) >= 0) {
            app.updates++;
            if (app.status.link == LINK_NONE || app.status.link == LINK_CONNECTING)
                app.status.link = LINK_ONLINE;
        } else {
            bad_frame("AIRCRAFT", len);
        }
        break;
    case F_AIRCRAFT2: {
        int complete;
        if (traffic_update2(&app.traffic, p, len, t, &proj, &complete) >= 0) {
            app.v2 = 1;
            if (complete) app.updates++;
            if (app.status.link == LINK_NONE || app.status.link == LINK_CONNECTING)
                app.status.link = LINK_ONLINE;
        } else {
            bad_frame("AIRCRAFT2", len);
        }
        break;
    }
    case F_HELLO:
        /* The feed restarted in mid-session (the Pi's flightradar, or an
         * ESP32 after a reset): it is back on its start-up area. Ask for
         * its CONFIG so check_centre() sends ours again at once. Before
         * the link is up the reply to our own CMD_HELLO does that. */
        if (app.link.state == LK_UP) {
            app.area_sent = app.centre_sent = 0;
            send0(CMD_GETCONFIG);
        }
        break;
    case F_ROUTE:
        got_route(p, len);
        break;
    case F_STATUS: {
        unsigned short n = len < 64 ? len : 64;
        memcpy(app.status.msg, p, n);
        app.status.msg[n] = 0;
        break;
    }
    case F_CONFIG:
        if (len >= 1) {
            static const short link[] = {LINK_NOWIFI, LINK_CONNECTING, LINK_ONLINE, LINK_FEEDERR};
            settings_parse(&app.config, p, len);
            check_centre();
            app.status.link = p[0] < 4 ? link[p[0]] : LINK_NONE;
            /* A fresh ESP32 has no network: the Atari is its setup screen */
            if (p[0] == 0 && !app.in_setup && !app.setup_declined) open_setup(t);
        }
        break;
    default:
        break;
    }
    if (app.in_setup) setup_on_frame(&app.setup, type, p, len, t);
}

/* Radius in km that covers the whole view (its half-diagonal, a little
 * generously), for CMD_SETAREA */
static unsigned short view_area_km(void)
{
    long hw = ((long)view.clip.x1 - view.clip.x0) / 2, hh = ((long)view.clip.y1 - view.clip.y0) / 2;
    long big = hw > hh ? hw : hh, small = hw > hh ? hh : hw;
    long km = (big + small / 2) * map.unit_m / 1000 + 1;   /* map units -> km, ~diagonal */
    return (unsigned short)(km < 10 ? 10 : km > 1000 ? 1000 : km);
}

/* The view's centre in degrees * 1e6 */
static void view_ll(long *lat6, long *lon6)
{
    if (!app.cx && !app.cy) {
        *lat6 = map.lat6;
        *lon6 = map.lon6;
    } else {
        proj_unpoint(&proj, app.cx, app.cy, lat6, lon6);
    }
}

static void send_area(void)
{
    unsigned char p[10];
    unsigned short r = view_area_km();
    long lat, lon;
    view_ll(&lat, &lon);
    p[0] = (unsigned char)(lat >> 24); p[1] = (unsigned char)(lat >> 16);
    p[2] = (unsigned char)(lat >> 8);  p[3] = (unsigned char)lat;
    p[4] = (unsigned char)(lon >> 24); p[5] = (unsigned char)(lon >> 16);
    p[6] = (unsigned char)(lon >> 8);  p[7] = (unsigned char)lon;
    p[8] = (unsigned char)(r >> 8);    p[9] = (unsigned char)r;
    send(CMD_SETAREA, p, sizeof p);
    app.area_lat6 = lat;
    app.area_lon6 = lon;
    app.area_km = r;
}

/* The Atari is in charge of what the ESP32 tracks: the area the view
 * shows, around the view's centre (the map's for v1 firmware). When CONFIG differs, send CMD_SETAREA
 * once; an ESP32 still on protocol v1 does not know it (its CONFIG has no
 * area), so it gets the v1 CMD_SETCENTER instead. If it still differs
 * after that, the ESP32 refused and the status line says so. */
static void check_centre(void)
{
    char *q;
    int centre_ok, area_ok;
    long lat, lon, dlat, dlon;
    if (!app.config.valid) return;
    view_ll(&lat, &lon);
    dlat = app.config.lat6 - lat;
    dlon = app.config.lon6 - lon;
    centre_ok = app.config.area_km ? dlat <= 1000 && dlat >= -1000 && dlon <= 1000 && dlon >= -1000
                                   : map_matches(&map, app.config.lat6, app.config.lon6);
    area_ok = app.config.area_km ? app.config.area_km == view_area_km()
                                 : app.area_sent && app.config.range_dam == map_range();
    if (centre_ok && area_ok) {
        app.area_sent = app.centre_sent = 0;   /* in step: send again if it drifts */
        if (!memcmp(app.status.msg, "ERR: 13", 7) || !memcmp(app.status.msg, "Centring", 8))
            app.status.msg[0] = 0;
        return;
    }
    if (!app.area_sent) {
        send_area();
        app.area_sent = 1;
        memcpy(app.status.msg, "Centring the ESP32 on the map", 30);
        return;
    }
    if (!app.config.area_km && !app.centre_sent) {   /* v1 firmware */
        send_map_centre();
        app.centre_sent = 1;
        return;
    }
    /* Sent, and the ESP32 still reports another centre: it refused */
    q = app.status.msg;
    memcpy(q, "ERR: 13 MAP MISMATCH: feed centre ", 34);
    q += 34;
    settings_deg(q, app.config.lat6, 1);
    q += strlen(q);
    *q++ = ' ';
    settings_deg(q, app.config.lon6, 0);
}

/* M: the GEM file selector over the desktop screen, then the new map */
static void change_map(void)
{
    static char path[128];
    map_t next;
    int r;
    cursor_remove();
    screen_exit();
    r = gem_pick("*.MAP", base_name(map_path), "Choose a location", path);
    {   /* clicks in the selector were its own */
        press_t e;
        while (mouse_press(&e)) {}
    }
    screen_init();
    text_init(screen_back());
    /* Maps are ~300 KB: free the old one first (a 1 MB machine cannot hold
     * two), and take it back if the new one does not load */
    if (r == 1) map_free(&map);
    if (r == 1 && map_load(path, &next) != MAP_OK) {
        map_load(map_path, &map);
        r = 0;
    }
    if (r == 1) {
        map = next;
        memcpy(map_path, path, sizeof map_path);
        memcpy(app.status.place, map.name, sizeof app.status.place);
        app.range_dam = map.range_dam;
        app.cx = app.cy = 0;
        app.selected = 0;   /* its path was in the old map's units */
        proj_init(&proj, map.lat6, map.lon6, (short)map.unit_m);
        if (app.v2) traffic_project(&app.traffic, &proj);   /* lat/lon known: re-project */
        else traffic_init(&app.traffic, STALE_TICKS);       /* v1 x/y were for the old centre */
        app.centre_sent = app.area_sent = 0;
        if (!memcmp(app.status.msg, "ERR: 13", 7)) app.status.msg[0] = 0;
        render_layer(screen_back());   /* first: the area sent is the new view's */
        check_centre();                /* tell the ESP32 about the new centre */
        return;
    }
    render_layer(screen_back());
}

/* P: the ESP32's maps by region (their names are "Region: Country"),
 * over WORLD.MAP when the store has it; Enter on a country loads it from
 * MAPS\ or downloads it (PROTOCOL.md CMD_MAPLIST, CMD_GETMAP) */
#define PICK_MAX MAPDL_MAX
static int before(const char *a, const char *b);
static void boot_frames(unsigned long t, int *config);
static void dl_progress(void);
static const char *pick_item[PICK_MAX];
static const mapdl_entry *pick_entry[PICK_MAX];
static char pick_region[PICK_MAX][24];
static char picked_region[24];
static map_t world;

/* The part of a "Region: Country" name before ": ", into buf (24) */
static void region_of(const char *name, char *buf)
{
    short i = 0;
    while (name[i] && i < 23 && !(name[i] == ':' && name[i + 1] == ' ')) {
        buf[i] = name[i];
        i++;
    }
    buf[name[i] == ':' ? i : 0] = 0;   /* no region: not a picker map */
}

static short collect_regions(void)
{
    short n = 0, i, k;
    for (i = 0; i < (short)dl.have; i++) {
        char r[24];
        region_of(dl.list[i].name, r);
        if (!r[0]) continue;
        for (k = 0; k < n && memcmp(pick_region[k], r, strlen(r) + 1); k++) {}
        if (k == n && n < PICK_MAX) memcpy(pick_region[n++], r, sizeof r);
    }
    for (i = 1; i < n; i++)   /* sorted */
        for (k = i; k > 0 && !before(pick_region[k - 1], pick_region[k]); k--) {
            char t[24];
            memcpy(t, pick_region[k], sizeof t);
            memcpy(pick_region[k], pick_region[k - 1], sizeof t);
            memcpy(pick_region[k - 1], t, sizeof t);
        }
    for (i = 0; i < n; i++) pick_item[i] = pick_region[i];
    return n;
}

static short collect_countries(const char *region)
{
    short n = 0, i;
    unsigned long rl = strlen(region);
    for (i = 0; i < (short)dl.have && n < PICK_MAX; i++) {
        const char *name = dl.list[i].name;
        if (!memcmp(name, region, rl) && name[rl] == ':' && name[rl + 1] == ' ') {
            pick_entry[n] = &dl.list[i];
            pick_item[n++] = name + rl + 2;
        }
    }
    return n;
}

/* Waits for the link, a frame at a time, as the start does (traffic in
 * between is dropped); until done() or 10 s without a map frame */
static void pick_wait(int (*done)(void))
{
    dl.last = now();
    while (!done() && (long)(now() - dl.last) < 10L * TICKS_PER_S) {
        int config = 0;
        boot_frames(now(), &config);
        mapdl_poll(&dl, now());
        Vsync();
    }
}

static int listed(void) { return dl.state != MD_LISTING; }
static int loaded(void) { return dl.state != MD_LOADING; }
static map_t *pic_of;   /* overview_in: whose picture */
static int overview_in(void)
{
    unsigned short i;
    for (i = 0; i < pic_of->nsect; i++)
        if (pic_of->sect[i].kind == MS_PICTURE) return 1;
    return dl.state != MD_LOADING;
}

/* A map of the store into m, from MAPS\\ or downloaded: whole, or (a
 * country) until its overview is in, the rest coming in the main loop
 * as at the start; MAP_OK */
static int fetch_map(const mapdl_entry *e, map_t *m, char *path, int whole)
{
    static dta_t dta;
    unsigned char *buf;
    int rc;
    mapdl_cache_name(e, path);
    Fsetdta(&dta);
    if (Fsfirst(path, 0) == 0 && dta.length == e->size) return map_load(path, m);
    buf = (unsigned char *)Malloc((long)e->size + 1);
    if ((long)buf <= 0) return MAP_ENOMEM;
    if ((rc = mapdl_get(&dl, e, m, buf, Getrez(), now())) != MAP_OK) return rc;
    memcpy(app.status.msg, "Loading the map from the ESP32...", 34);
    status_draw(screen_front(), &app.status);
    pic_of = m;
    pick_wait(whole ? loaded : overview_in);
    if (dl.state == MD_FAILED || (dl.state == MD_LOADING && (whole || !overview_in()))) {
        map_free(m);
        dl.state = MD_IDLE;
        return MAP_ETRUNC;
    }
    if (dl.state == MD_DONE) {
        mapdl_save(&dl);
        dl.state = MD_IDLE;
    }
    return MAP_OK;
}

/* The world behind the region list: the layer drawn from WORLD.MAP with
 * a view of its own (the map's view and globals stay as they are) */
static void world_layer(void)
{
    screen_t l = *screen_back();
    mapstyle_t st;
    mapview_t wv;
    short pw = panel_width(&l);
    mv_init(&wv, screen_back(), pw, 0, l.width - pw, l.height - status_height(), 0, 0, world.range_dam);
    l.base = (unsigned char *)layer;
    mv_style(&l, &st);
    mv_render(&wv, &l, &world, &st);
    panel_stale = 1;
}

static void open_picker(const screen_t *s)
{
    const mapdl_entry *w;
    char path[20];
    if (app.link.state != LK_UP) {   /* a serial port or the test files (Hatari on Windows) */
        memcpy(app.status.msg, "ERR: 01 No ESP32: its maps cannot be listed", 44);
        return;
    }
    if (dl.state == MD_LOADING) {
        dl_progress();
        return;
    }
    mapdl_list(&dl, now());
    pick_wait(listed);
    if ((app.picker.count = collect_regions()) == 0) {
        memcpy(app.status.msg, "The ESP32 has no maps by region (make mappack)", 47);
        return;
    }
    if (!world.mem && (w = mapdl_find(&dl, "World")) != 0 && fetch_map(w, &world, path, 1) != MAP_OK)
        world.mem = 0;
    if (world.mem) world_layer();
    app.status.msg[0] = 0;
    app.picker.sel = app.picker.top = 0;
    app.picker.rows = s->height >= 400 ? 10 : 5;
    app.in_picker = 1;
}

static void close_picker(void)
{
    app.in_picker = 0;
    if (world.mem) {
        map_free(&world);
        memset(&world, 0, sizeof world);
    }
    render_layer(screen_back());
}

/* Enter on a country: that map instead of this one, as M's file does */
static void pick_country(const mapdl_entry *e)
{
    static char path[20];
    close_picker();
    map_free(&map);   /* a 1 MB machine cannot hold two; the download goes on into map */
    if (fetch_map(e, &map, path, 0) != MAP_OK) {
        memcpy(app.status.msg, "ERR: 45 Map not found", 22);
        map_load(map_path, &map);
        render_layer(screen_back());
        return;
    }
    memcpy(map_path, path, sizeof path);
    memcpy(app.status.place, map.name, sizeof app.status.place);
    app.status.msg[0] = 0;
    app.range_dam = map.range_dam;
    app.cx = app.cy = 0;
    app.selected = 0;
    proj_init(&proj, map.lat6, map.lon6, (short)map.unit_m);
    if (app.v2) traffic_project(&app.traffic, &proj);
    else traffic_init(&app.traffic, STALE_TICKS);
    app.centre_sent = app.area_sent = 0;
    render_layer(screen_back());
    check_centre();
}

/* The list along the bottom of the map area, over the southern ocean:
 * the continents stay in view */
static void draw_picker(screen_t *s)
{
    short lh = ui_line_height(), pw = panel_width(s), h = (app.picker.rows + 3) * lh + 8;
    short x = pw + 4, w = s->width - pw - 8, y = s->height - status_height() - h - 4, cy;
    cy = ui_box(s, x, y, w, h, app.in_picker == 1 ? "Region" : picked_region);
    ui_list_draw(s, x + 4, cy, w - 8, &app.picker, pick_item, 0);
    text_draw(s, x + 8, y + h - lh - 2, "Enter: open  Esc: back", screen_pen(C_STATUS), TEXT_TRANSPARENT);
}

/* M on a map with airports: a list of them by name (the map's points,
 * sorted); Enter goes there as a click on its marker does. */
#define PLACES_MAX 64
static char place_name[PLACES_MAX][32];
static const char *place_item[PLACES_MAX];
static short place_x[PLACES_MAX], place_y[PLACES_MAX];

static int before(const char *a, const char *b)
{
    while (*a && *a == *b) a++, b++;
    return (unsigned char)*a < (unsigned char)*b;
}

static short collect_places(void)
{
    unsigned short i, k;
    short n = 0, j;
    for (i = 0; i < map.nsect; i++) {
        const unsigned char *q = map.sect[i].data;
        if (map.sect[i].kind != MS_POINTS) continue;
        for (k = 0; k < map.sect[i].count && n < PLACES_MAX; k++, q += 6 + q[1] + (q[1] & 1)) {
            char name[32];
            short x = ((const short *)q)[1], y = ((const short *)q)[2];
            if (q[0] != 1) continue;
            memcpy(name, q + 6, q[1]);
            name[q[1]] = 0;
            /* Insertion by name: 38 airports */
            for (j = n; j > 0 && before(name, place_name[j - 1]); j--) {
                memcpy(place_name[j], place_name[j - 1], sizeof place_name[j]);
                place_x[j] = place_x[j - 1];
                place_y[j] = place_y[j - 1];
            }
            memcpy(place_name[j], name, sizeof name);
            place_x[j] = x;
            place_y[j] = y;
            n++;
        }
    }
    for (j = 0; j < n; j++) place_item[j] = place_name[j];
    app.place_names = place_item;
    return n;
}

/* The link's port and rate in words (Settings and the D box) */
static const char *port_name(void)
{
    return use_file ? "ESP32.IN (test)"
           : app.port == SERIAL_MODEM1 ? "Modem 1, 19200 baud"
           : app.baud == BAUD_FAST ? "Modem 2, 57600 baud" : "Modem 2, 19200 baud";
}

/* D (B-118): the receiver's counters, for a link that misbehaves */
static void draw_diag(screen_t *s, unsigned long t)
{
    static const char *const label[] = {"Frames", "Bad CRC", "Skipped", "Last frame", "Update", "Port"};
    short lh = ui_line_height(), fg = screen_pen(C_STATUS);
    short w = s->width >= 640 ? 400 : 296, h = 8 * lh + text_height() + 16;
    short x = (s->width - w) / 2, y = (s->height - h) / 2, cy, i;
    char v[6][28], *q;

    fmt_uint(v[0], app.frames, 1);
    fmt_uint(v[1], rx.crc_errors, 1);
    q = v[2] + fmt_uint(v[2], rx.skipped, 1);
    memcpy(q, " bytes", 7);
    if (!app.frames) {
        memcpy(v[3], "none yet", 9);
    } else {
        q = v[3] + fmt_uint(v[3], (t - app.last_rx) / TICKS_PER_S, 1);
        memcpy(q, " s ago", 7);
    }
    if (!app.traffic.parts) {
        memcpy(v[4], "-", 2);
    } else {
        q = v[4];
        *q++ = '#';
        q += fmt_uint(q, app.traffic.update, 1);
        memcpy(q, ", part ", 7);
        q += 7;
        q += fmt_uint(q, (unsigned long)app.traffic.part + 1, 1);
        memcpy(q, " of ", 4);
        q += 4;
        q += fmt_uint(q, app.traffic.parts, 1);
        *q = 0;
    }
    memcpy(v[5], port_name(), strlen(port_name()) + 1);
    cy = ui_box(s, x, y, w, h, "Link");
    for (i = 0; i < 6; i++, cy += lh) {
        text_draw(s, x + 8, cy, label[i], fg, TEXT_TRANSPARENT);
        text_draw(s, x + 8 + 11 * TEXT_WIDTH, cy, v[i], fg, TEXT_TRANSPARENT);
    }
    text_draw(s, x + 8, cy + lh / 2, "D or Esc closes this.", fg, TEXT_TRANSPARENT);
}

static void draw_places(screen_t *s)
{
    short lh = ui_line_height(), w = s->width >= 640 ? 400 : 296, h = (app.places.rows + 3) * lh + 8;
    short x = (s->width - w) / 2, y = (s->height - h) / 2, cy;
    cy = ui_box(s, x, y, w, h, "Go to airport");
    ui_list_draw(s, x + 4, cy, w - 8, &app.places, place_item, 0);
    text_draw(s, x + 8, y + h - lh - 2, "Enter: go  Esc: back  M: other map", screen_pen(C_STATUS),
              TEXT_TRANSPARENT);
}

/* More of a map still being read (max bytes, 0: the rest). On an error
 * the sections already in stay usable; the rest is given up. */
static void dl_progress(void)
{
    char *q = app.status.msg;
    memcpy(q, "Map from the ESP32: ", 20);
    q += 20;
    q += fmt_uint(q, dl.want.size ? dl.next / (dl.want.size / 100 + 1) : 0, 1);
    memcpy(q, "% in", 5);
}

static void load_map(long max)
{
    int rc = max ? map_step(&map, max) : map_finish(&map);
    if (rc < 0) {
        Fclose((short)map.fh);
        map.fh = -1;
        memcpy(app.status.msg, "ERR: 12 Map file damaged: part of the map is missing", 53);
    }
}

/* Where the selected aircraft flies from and to: asked of the ESP32 once
 * per selection (it looks the callsign up), answered by F_ROUTE */
static char route_callsign[9];

static void ask_route(const aircraft_t *a)
{
    unsigned char p[16];
    short i;
    app.route_from[0] = app.route_to[0] = 0;
    app.route_state = 0;
    sel_route.from_ok = sel_route.to_ok = 0;
    if (!a->callsign[0] || app.demo) return;
    memset(p, ' ', 8);
    for (i = 0; a->callsign[i]; i++) p[i] = (unsigned char)a->callsign[i];
    memcpy(route_callsign, a->callsign, sizeof route_callsign);
    p[8] = (unsigned char)(a->lat6 >> 24); p[9] = (unsigned char)(a->lat6 >> 16);
    p[10] = (unsigned char)(a->lat6 >> 8); p[11] = (unsigned char)a->lat6;
    p[12] = (unsigned char)(a->lon6 >> 24); p[13] = (unsigned char)(a->lon6 >> 16);
    p[14] = (unsigned char)(a->lon6 >> 8); p[15] = (unsigned char)a->lon6;
    send(CMD_ROUTE, p, sizeof p);
    app.route_state = 1;
}

/* "ARN " -> "ARN" */
static void iata(char *dst, const unsigned char *src)
{
    short n = 4;
    while (n && src[n - 1] == ' ') n--;
    memcpy(dst, src, (unsigned long)n);
    dst[n] = 0;
}

static void got_route(const unsigned char *p, unsigned short len)
{
    short n = 8;
    char cs[9];
    if (len < 17 || app.route_state != 1) return;
    while (n && p[n - 1] == ' ') n--;
    memcpy(cs, p, (unsigned long)n);
    cs[n] = 0;
    if (strlen(cs) != strlen(route_callsign) || memcmp(cs, route_callsign, (unsigned long)n)) return;
    if (p[16] & 1) {
        iata(app.route_from, p + 8);
        iata(app.route_to, p + 12);
        if (len >= 33) {   /* the airports' positions, onto the map */
            sel_route.from_ok = (short)proj_point(&proj, rd32s(p + 17), rd32s(p + 21), &sel_route.from_x,
                                                  &sel_route.from_y);
            sel_route.to_ok = (short)proj_point(&proj, rd32s(p + 25), rd32s(p + 29), &sel_route.to_x,
                                                &sel_route.to_y);
        }
    }
    app.route_state = 2;
    panel_stale = 1;
}

/* Drawing a view takes seconds: say so on the shown screen first. Zooming
 * in, outline the area the new view will cover; always "Drawing map..." on
 * the status line. (Traffic waits meanwhile: nothing is read until the new
 * frame.) */
static void announce(short cx, short cy, unsigned short range)
{
    screen_t *f = screen_front();
    status_t note = app.status;
    app.busy_x1 = app.busy_x0 - 1;
    cursor_remove();
    cursor_forget();
    if (range < app.range_dam) {
        mapview_t nv;
        short c = screen_pen(C_LABEL), x0, y0, x1, y1, l = view.ax, r = view.ax + view.aw - 1;
        short t = view.ay, b = view.ay + view.ah - 1;
        mv_init(&nv, f, view.ax, view.ay, view.aw, view.ah, cx, cy, range);
        x0 = mv_x(&view, nv.clip.x0);
        x1 = mv_x(&view, nv.clip.x1);
        y0 = mv_y(&view, nv.clip.y1);   /* north is up */
        y1 = mv_y(&view, nv.clip.y0);
        if (x0 < l) x0 = l;
        if (x1 > r) x1 = r;
        if (y0 < t) y0 = t;
        if (y1 > b) y1 = b;
        if (x0 < x1 && y0 < y1) {
            gfx_box(f, x0, y0, x1, y0, c);
            gfx_box(f, x0, y1, x1, y1, c);
            gfx_box(f, x0, y0, x0, y1, c);
            gfx_box(f, x1, y0, x1, y1, c);
            app.busy_x0 = x0;
            app.busy_y0 = y0;
            app.busy_x1 = x1;
            app.busy_y1 = y1;
        }
    }
    memcpy(note.msg, "Drawing map...", 15);
    status_draw(f, &note);
    if (app.opts->on_busy) app.opts->on_busy(&app);
}

/* A new view: draw its map and tell the ESP32 about its area */
static void go_to(const screen_t *s, short cx, short cy, unsigned short range)
{
    if (dl.state == MD_LOADING) {   /* views but the first need the whole map */
        dl_progress();
        return;
    }
    announce(cx, cy, range);
    if (map.fh >= 0) load_map(0);   /* views but the first need all of it */
    app.cx = cx;
    app.cy = cy;
    app.range_dam = range;
    render_layer(s);
    app.area_sent = 0;
    check_centre();
}

/* The mouse: the arrow follows it on the shown screen once it has moved;
 * presses become single or double clicks (single_click, double_click).
 * Returns nonzero when the view or the hovered aircraft changed. */
static mouse_t mouse;
static int mouse_seen, cursor_on;

/* An airport at the detail zoom: 200 km, or a step closer if already
 * that close */
static void go_airport(const screen_t *s, short x, short y)
{
    unsigned short detail = (unsigned short)(200000L / map.unit_m);
    go_to(s, x, y, app.range_dam > detail ? detail : zoom_step(app.range_dam, map.unit_m, -1));
}

/* F (B-117): within a quarter of the view from an edge? A pan redraws
 * the map layer (about 0.94 s in ST Low), so the view moves only then. */
static int near_edge(const aircraft_t *a)
{
    short px = mv_x(&view, a->x), py = mv_y(&view, a->y);
    return px < view.ax + view.aw / 4 || px >= view.ax + view.aw - view.aw / 4 || py < view.ay + view.ah / 4 ||
           py >= view.ay + view.ah - view.ah / 4;
}

/* / (B-119): find an aircraft by part of its callsign or registration */
static void draw_find(screen_t *s)
{
    short lh = ui_line_height(), fg = screen_pen(C_STATUS);
    short w = s->width >= 640 ? 400 : 296, h = 4 * lh + text_height() + 16;
    short x = (s->width - w) / 2, y = (s->height - h) / 2, cy;
    cy = ui_box(s, x, y, w, h, "Find aircraft");
    text_draw(s, x + 8, cy, "Callsign or registration:", fg, TEXT_TRANSPARENT);
    ui_field_draw(s, x + 8, cy + lh, w - 16, &app.find);
    text_draw(s, x + 8, cy + 2 * lh + lh / 2, app.in_find == 2 ? "No aircraft matches." : "Enter finds, Esc closes.",
              fg, TEXT_TRANSPARENT);
}

/* Enter in the find box: select the first match; fly there when it is
 * off the view or the view is the whole map (nothing is selected there) */
static void find_go(const screen_t *s)
{
    const aircraft_t *a = traffic_find(&app.traffic, app.find.text);
    short px, py;
    if (!a) {
        app.in_find = 2;
        return;
    }
    app.in_find = 0;
    app.selected = a->icao;
    px = mv_x(&view, a->x);
    py = mv_y(&view, a->y);
    if (mv_level(&view, &map) == ML_OVERVIEW || px < view.ax || px >= view.ax + view.aw || py < view.ay ||
        py >= view.ay + view.ah)
        go_airport(s, a->x, a->y);
}

/* A click on an airport: only its traffic (the ESP32 filters by route,
 * CMD_FILTER), or all again when it is the airport already shown. The
 * table starts over, so the next update holds just the airport's. */
static void airport_filter(const char *name)
{
    unsigned char p[4];
    short n = 0;
    if (app.demo) return;
    memset(p, ' ', sizeof p);
    while (n < 4 && name[n] && name[n] != ' ') {
        p[n] = (unsigned char)name[n];
        n++;
    }
    if ((short)strlen(app.filter) == n && !memcmp(app.filter, name, (unsigned long)n)) {
        n = 0;   /* again: every aircraft */
        memset(p, ' ', sizeof p);
    }
    memcpy(app.filter, p, (unsigned long)n);
    app.filter[n] = 0;
    send(CMD_FILTER, p, sizeof p);
    traffic_init(&app.traffic, STALE_TICKS);
    app.hover = 0;
}

/* Clicks (user, 2026-09-28): left once re-centres (or selects an
 * aircraft, or centres on an airport), left twice zooms in a step there,
 * right once zooms out a step, right twice goes to the whole map */
#define DOUBLE_TICKS 60   /* 0.3 s for the second press, timed by the mouse interrupt */
static short pend_btn, pend_x, pend_y;
static unsigned long pend_t;

static int single_click(const screen_t *s, short b, short mx, short my)
{
    short x, y;
    if (b == MOUSE_RIGHT) {   /* a zoom step out (the details close with their X) */
        unsigned short out = zoom_step(app.range_dam, map.unit_m, 1);
        if (out == app.range_dam || out >= map.range_dam) {   /* the widest: the whole map */
            if (app.cx || app.cy || app.range_dam != map.range_dam) go_to(s, 0, 0, map.range_dam);
        } else {
            go_to(s, app.cx, app.cy, out);
        }
        return 1;
    }
    {   /* On an aircraft: select it (the panel shows it); elsewhere: clear.
         * An airport marker under the click as well: the nearer wins, a
         * tie the airport. On the whole-country view nothing is selected. */
        const aircraft_t *hit = mv_level(&view, &map) == ML_OVERVIEW ? 0 : ac_at(&app.traffic, &view, mx, my);
        char name[32];
        int port = mv_airport_named(&view, &map, mx, my, &x, &y, name);
        if (hit && port) {
            short ax = mv_x(&view, hit->x) - mx, ay = mv_y(&view, hit->y) - my;
            short px = mv_x(&view, x) - mx, py = mv_y(&view, y) - my;
            if (ax * ax + ay * ay >= px * px + py * py) hit = 0;
        }
        app.selected = hit ? hit->icao : 0;
        if (hit) return 1;
        if (port) airport_filter(name);
        else mv_unproject(&view, mx, my, &x, &y);
    }
    go_to(s, x, y, app.range_dam);   /* re-centre there (on the airport, if one) */
    return 1;
}

static int double_click(const screen_t *s, short b, short mx, short my)
{
    short x, y;
    if (b == MOUSE_RIGHT) {   /* the whole map */
        if (app.cx || app.cy || app.range_dam != map.range_dam) go_to(s, 0, 0, map.range_dam);
        return 1;
    }
    if (mv_airport_at(&view, &map, mx, my, &x, &y)) {
        /* An airport: straight to the second-closest step, centred on it
         * (user, 2026-09-30: Z5/6 on SWEDEN.MAP, 50 km); that close
         * already, a step in as elsewhere */
        unsigned short in = app.range_dam, next, near;
        while ((next = zoom_step(in, map.unit_m, -1)) != in) in = next;   /* the closest */
        near = zoom_step(in, map.unit_m, 1);
        go_to(s, x, y, app.range_dam > near ? near : zoom_step(app.range_dam, map.unit_m, -1));
        return 1;
    }
    mv_unproject(&view, mx, my, &x, &y);
    go_to(s, x, y, zoom_step(app.range_dam, map.unit_m, -1));   /* a step in, there */
    return 1;
}

/* A press from the queue (mouse.c), at its own place and time */
static int press(const screen_t *s, const press_t *e)
{
    short b = e->buttons & MOUSE_LEFT ? MOUSE_LEFT : MOUSE_RIGHT;
    int changed = 0;
    if (app.in_setup || app.in_settings || app.in_offer || app.in_places || app.in_picker || app.in_help ||
        app.in_find)
        return 0;
    if (b == MOUSE_LEFT && app.selected) {   /* the details' X: closes them, at once */
        short x0, y0, x1, y1;
        panel_close_box(s, &x0, &y0, &x1, &y1);
        if (e->x >= x0 && e->x <= x1 && e->y >= y0 && e->y <= y1) {
            app.selected = 0;
            return 1;
        }
    }
    if (e->x < view.ax || e->y < view.ay || e->y >= view.ay + view.ah) return 0;   /* the map only */
    app.follow = 0;   /* a click on the map ends following */
    if (pend_btn == b && e->t - pend_t <= DOUBLE_TICKS && e->x - pend_x <= 4 && pend_x - e->x <= 4 &&
        e->y - pend_y <= 4 && pend_y - e->y <= 4) {
        pend_btn = 0;
        return double_click(s, b, e->x, e->y);
    }
    if (pend_btn) changed = single_click(s, pend_btn, pend_x, pend_y);   /* elsewhere: that one first */
    pend_btn = b;
    pend_x = e->x;
    pend_y = e->y;
    pend_t = e->t;
    return changed;
}

static int mouse_poll(const screen_t *s)
{
    mouse_t m;
    press_t e;
    int changed = 0;
    if (app.opts->get_mouse) app.opts->get_mouse(&app, &m);
    else mouse_read(&m);
    if (!mouse_seen) {
        mouse = m;
        mouse_seen = 1;
        return changed;
    }
    if (m.x != mouse.x || m.y != mouse.y) {
        const aircraft_t *h = ac_at(&app.traffic, &view, m.x, m.y);
        char port[32];
        short x, y;
        cursor_on = 1;
        cursor_draw(screen_front(), m.x, m.y);
        if (h != app.hover) {   /* its label: redraw now, not at the next update */
            app.hover = h;
            changed = 1;
        }
        /* An airport's name when no aircraft is under the mouse */
        port[0] = 0;
        if (!h && m.x >= view.ax && m.y < view.ay + view.ah) mv_airport_named(&view, &map, m.x, m.y, &x, &y, port);
        if (strlen(port) != strlen(app.hover_port) || memcmp(port, app.hover_port, strlen(port))) {
            memcpy(app.hover_port, port, sizeof port);
            changed = 1;
        }
    }
    mouse = m;
    while (mouse_press(&e)) changed |= press(s, &e);
    /* A press waits for a second one: a double click, or on its own once
     * the window has passed */
    if (pend_btn && now() - pend_t > DOUBLE_TICKS) {
        changed |= single_click(s, pend_btn, pend_x, pend_y);
        pend_btn = 0;
    }
    return changed;
}

/* Modem 2 first (the faster port), Modem 1 without an SCC */
static int open_serial(void)
{
    app.port = SERIAL_MODEM2;
    app.baud = 19200;
    if (serial_open_port(app.port) == 0) return 0;
    app.port = SERIAL_MODEM1;
    return serial_open_port(app.port);
}

/* The next probe goes out on the other serial port */
static void other_port(void)
{
    int to = app.port == SERIAL_MODEM2 ? SERIAL_MODEM1 : SERIAL_MODEM2;
    serial_close();
    if (serial_open_port(to) == 0) app.port = (short)to;
    else serial_open_port(app.port);   /* no Modem 2 (no SCC): stay */
    app.baud = 19200;
    app.baud_state = BD_IDLE;
    rx_reset();
}

static void update_status(void)
{
    status_t *st = &app.status;
    short levels, n = zoom_level(app.range_dam, map.range_dam, map.unit_m, &levels);
    if (levels) {   /* "3/6" */
        short k = (short)fmt_uint(st->zoom, (unsigned long)n, 1);
        st->zoom[k] = '/';
        fmt_uint(st->zoom + k + 1, (unsigned long)levels, 1);
    } else {
        st->zoom[0] = 0;
    }
    st->aircraft = app.traffic.count;
    st->spin = (unsigned short)app.updates;
    st->age_s = app.updates ? (long)app.traffic.age + (long)((now() - app.traffic.updated) / TICKS_PER_S)
                            : -1;
}

static long next_key(void)
{
    if (app.opts->get_key) return app.opts->get_key(&app);
    return Bconstat(DEV_CON) ? Bconin(DEV_CON) : -1;
}

/* Returns nonzero when the user asked to quit. */
static int keys(const screen_t *s, int *dirty, unsigned long t)
{
    long k;
    while ((k = next_key()) >= 0) {
        char c = (char)(k & 0xff);
        if (app.in_help) {   /* any key closes it, and does nothing else */
            app.in_help = 0;
            *dirty = 1;
            continue;
        }
        if (app.in_find) {
            int r = ui_field_key(&app.find, ui_key_from(k));
            *dirty = 1;
            if (r == UI_ACCEPT) find_go(s);
            else if (r == UI_CANCEL) app.in_find = 0;
            else if (r == UI_CHANGED) app.in_find = 1;   /* a new text: the old "no match" goes */
            continue;
        }
        if (app.in_setup) {
            setup_key(&app.setup, ui_key_from(k), t);
            *dirty = 1;
            continue;
        }
        if (app.in_offer) {
            int r = ui_buttons_key(&app.offer, ui_key_from(k));
            *dirty = 1;
            if (r == UI_ACCEPT || r == UI_CANCEL) {
                app.in_offer = 0;
                if (r == UI_ACCEPT && app.offer.sel == 0) start_demo(t);
            }
            continue;
        }
        if (app.in_picker) {
            int r = ui_list_key(&app.picker, ui_key_from(k));
            *dirty = 1;
            if (r == UI_ACCEPT && app.in_picker == 1) {   /* a region: its countries */
                memcpy(picked_region, pick_region[app.picker.sel], sizeof picked_region);
                app.picker.count = collect_countries(picked_region);
                app.picker.sel = app.picker.top = 0;
                app.in_picker = 2;
            } else if (r == UI_ACCEPT) {
                pick_country(pick_entry[app.picker.sel]);
            } else if (r == UI_CANCEL && app.in_picker == 2) {   /* back to the regions */
                app.picker.count = collect_regions();
                app.picker.sel = app.picker.top = 0;
                app.in_picker = 1;
            } else if (r == UI_CANCEL) {
                close_picker();
            }
            continue;
        }
        if (app.in_places) {
            int r = ui_list_key(&app.places, ui_key_from(k));
            *dirty = 1;
            if (r == UI_ACCEPT) {
                app.in_places = 0;
                go_airport(s, place_x[app.places.sel], place_y[app.places.sel]);
            } else if (r == UI_CANCEL) {
                app.in_places = 0;
            } else if (c == 'm' || c == 'M') {   /* another .MAP file after all */
                app.in_places = 0;
                change_map();
            }
            continue;
        }
        if (app.in_settings) {
            int act = settings_key(&app.settings, ui_key_from(k));
            *dirty = 1;
            if (act == SET_NONE) continue;
            app.in_settings = 0;
            if (act == SET_CHANGE) {
                open_setup(t);
            } else if (act == SET_FORGET) {
                app.setup_declined = 0;   /* the no-wifi CONFIG reopens setup */
                send0(CMD_FORGET);
            }
            continue;
        }
        if (app.follow && (c == 'f' || c == 'F' || c == 27)) {   /* before Esc quits */
            app.follow = 0;
            *dirty = 1;
            continue;
        }
        if ((c == 'f' || c == 'F') && app.selected) {
            app.follow = 1;
            *dirty = 1;
            continue;
        }
        if (app.in_diag && (c == 'd' || c == 'D' || c == 27)) {   /* before Esc quits */
            app.in_diag = 0;
            *dirty = 1;
            continue;
        }
        if (c == '/') {
            memset(&app.find, 0, sizeof app.find);
            app.find.max = 8;
            app.in_find = 1;
            *dirty = 1;
            continue;
        }
        if (c == 'd' || c == 'D') {
            app.in_diag = 1;
            *dirty = 1;
            continue;
        }
        if (((k >> 16) & 0xff) == SC_HELP) {
            app.in_help = 1;
            *dirty = 1;
            continue;
        }
        if (c == 's' || c == 'S') {
            settings_open(&app.settings);
            app.settings.port = port_name();
            app.in_settings = 1;
            *dirty = 1;
            continue;
        }
        if (c == 'q' || c == 'Q' || c == 27) return 1;
        if (c == 'm' || c == 'M') {
            if ((app.places.count = collect_places()) > 0) {
                app.places.sel = app.places.top = 0;
                app.places.rows = s->height >= 400 ? 24 : 12;
                app.in_places = 1;
            } else {
                change_map();   /* no airports in this map: the file selector */
            }
            *dirty = 1;
            continue;
        }
        if (c == 'p' || c == 'P') {
            open_picker(s);
            *dirty = 1;
            continue;
        }
        if (c == 'w' || c == 'W') {
            open_setup(t);
            *dirty = 1;
            continue;
        }
        if ((c == '+' || c == '=' || c == '-') &&
            zoom_step(app.range_dam, map.unit_m, c == '-' ? 1 : -1) != app.range_dam) {
            go_to(s, app.cx, app.cy, zoom_step(app.range_dam, map.unit_m, c == '-' ? 1 : -1));
            *dirty = 1;
        } else if (c == 'l' || c == 'L') {
            app.labels = !app.labels;
            *dirty = 1;
        }
    }
    return 0;
}

/* The link before any map: probes on Modem 2 and Modem 1 in turn (as the
 * main loop does), then 57600 on Modem 2; 1 once CONFIG came, 0 when
 * nothing answered in 10 s. Frames other than the link's are dropped. */
static void boot_frames(unsigned long t, int *config)
{
    static unsigned char buf[1024];
    int i, n;
    while ((n = link_read(buf, sizeof buf)) > 0)
        for (i = 0; i < n;) {
            i += pp_feed_n(&rx, buf + i, (unsigned short)(n - i), t);
            while (pp_next(&rx)) {
                unsigned char type = pp_type(&rx);
                const unsigned char *p = pp_payload(&rx);
                unsigned short len = pp_len(&rx);
                app.last_rx = t;
                app.frames++;
                baud_mark = rx.skipped;
                if (pp_version(&rx) == PROTO_VERSION) {
                    if (type == F_CONFIG) {
                        *config = 1;
                        baud_on_config(t);
                    } else if (type == F_BAUD) {
                        baud_on_answer(p, len, t);
                    } else {
                        mapdl_frame(&dl, type, p, len, t);
                    }
                }
                pp_consume(&rx);
            }
        }
}

static int boot_link(void)
{
    unsigned long t0 = now(), next = t0;
    int config = 0, tries = 0;
    Cconws("ADSB: looking for the ESP32 on Modem 2 and Modem 1...\r\n");
    while ((long)(now() - t0) < 10L * TICKS_PER_S) {
        unsigned long t = now();
        if ((long)(t - next) >= 0) {
            if (tries++) other_port();
            send0(CMD_HELLO);
            next = t + TICKS_PER_S;
        }
        boot_frames(t, &config);
        if (config) break;
        Vsync();
    }
    if (!config) return 0;
    while (app.baud_state == BD_ASKED || app.baud_state == BD_SWITCHED) {   /* the speed, first */
        unsigned long t = now();
        boot_frames(t, &config);
        baud_poll(t);
        Vsync();
    }
    return 1;
}

/* No .MAP next to the program: the ESP32's map list, then its first map
 * from MAPS\ if a copy is there, else downloaded until this screen's
 * overview is in (the rest comes during the main loop). Without an ESP32,
 * any copy in MAPS\. Returns MAP_OK with map ready as far as it goes,
 * path set to the copy. */
static int remote_map(char *path)
{
    static dta_t dta;
    const mapdl_entry *e;
    unsigned char *buf;
    unsigned long t0;
    int rc;
    mapdl_init(&dl, send);
    rx_reset();
    if ((booted = boot_link()) != 0) {
        mapdl_list(&dl, now());
        t0 = now();
        while (dl.state == MD_LISTING && (long)(now() - t0) < 10L * TICKS_PER_S) {
            int config = 0;
            boot_frames(now(), &config);
            mapdl_poll(&dl, now());
            Vsync();
        }
        if (dl.state == MD_LISTED && dl.have) {
            e = &dl.list[0];
            mapdl_cache_name(e, path);
            Fsetdta(&dta);
            if (Fsfirst(path, 0) == 0 && dta.length == e->size) {
                app.map_from = MF_CACHE;
                dl.state = MD_IDLE;
                return map_open(path, &map, Getrez());
            }
            Cconws("ADSB: loading the map from the ESP32...\r\n");
            buf = (unsigned char *)Malloc((long)e->size + 1);
            if ((long)buf <= 0) return MAP_ENOMEM;
            if ((rc = mapdl_get(&dl, e, &map, buf, Getrez(), now())) != MAP_OK) return rc;
            app.map_from = MF_DOWNLOAD;
            /* The points and this screen's picture: the overview can show */
            while (dl.state == MD_LOADING) {
                unsigned short i;
                int pic = 0, config = 0;
                for (i = 0; i < map.nsect; i++) pic |= map.sect[i].kind == MS_PICTURE;
                if (pic) break;
                boot_frames(now(), &config);
                mapdl_poll(&dl, now());
            }
            return dl.state == MD_FAILED ? MAP_ETRUNC : MAP_OK;
        }
    }
    /* Offline: any copy made before */
    Fsetdta(&dta);
    if (Fsfirst("MAPS\\*.MAP", 0) != 0) return MAP_ENOENT;
    memcpy(path, "MAPS\\", 5);
    memcpy(path + 5, dta.name, sizeof dta.name);
    app.map_from = MF_CACHE;
    return map_open(path, &map, Getrez());
}

int app_run(const app_opts *o)
{
    static char path[128];
    int maps;
    screen_t *s;
    static unsigned char buf[1024];   /* a read's worth: fewer passes through the parser */
    unsigned long last_second = 0;
    long last_age = -2;
    int dirty = 1, quit = 0, rc, status_only = 0;

    memset(&app, 0, sizeof app);
    mapdl_init(&dl, send);
    booted = 0;
    app.opts = o;
    app.rx = &rx;
    app.labels = 0;   /* labels on hover; L shows them all */
    app.status.link = LINK_NONE;
    traffic_init(&app.traffic, STALE_TICKS);

    if (o->map) {
        memcpy(path, o->map, strlen(o->map) + 1);
    } else if ((maps = find_maps(path)) == 0) {
        use_file = filelink_present();
        if (!use_file) open_serial();
        if (use_file || (rc = remote_map(path)) != MAP_OK) {
            Cconws("ADSB: ERR: 10 no .MAP file next to the program, none from the ESP32.\r\n");
            return -2;
        }
    } else if (maps > 1 && Fsfirst("SWEDEN.MAP", 0) == 0) {
        memcpy(path, "SWEDEN.MAP", 11);   /* the whole country first; M picks another */
    } else if (maps > 1) {
        /* Several locations: let the user pick with the GEM file selector.
         * Cancel, or no AES (AUTO folder), keeps the first one found. */
        static char picked[128];
        if (gem_pick("*.MAP", path, "Choose a location", picked) == 1)
            memcpy(path, picked, sizeof picked);
    }
    memcpy(map_path, path, sizeof map_path);
    /* From a floppy the map takes seconds: read up to the picture for this
     * screen (it comes early in the file) and show that, then the rest a
     * little per pass of the loop */
    rc = app.map_from == MF_DOWNLOAD ? MAP_OK
       : app.map_from == MF_CACHE ? rc
       : map_open(path, &map, Getrez());
    while (rc == MAP_OK) {
        unsigned short i;
        int pic = 0;
        for (i = 0; i < map.nsect; i++) pic |= map.sect[i].kind == MS_PICTURE;
        if (pic || (rc = map_step(&map, 8192L)) == 1) {
            rc = MAP_OK;
            break;
        }
    }
    if (rc != MAP_OK) {
        map_free(&map);
        Cconws("ADSB: ERR: 11 cannot read the .MAP file.\r\n");
        return -2;
    }
    app.range_dam = map.range_dam;
    app.map = &map;
    memcpy(app.status.place, map.name, sizeof app.status.place);
    proj_init(&proj, map.lat6, map.lon6, (short)map.unit_m);
    use_file = filelink_present();
    if (use_file) {
        if (filelink_open() != 0) return -3;
    } else if (!app.port && open_serial() != 0) {
        return -3;
    }
    {   /* who we are, until the ESP32 says something */
        char *q = app.status.msg;
        const char *what = use_file ? "Test feed ESP32.IN, " : "";
        memcpy(q, "ADSB " ADSB_VERSION ", ", 7 + sizeof ADSB_VERSION);
        q += strlen(q);
        memcpy(q, what, strlen(what) + 1);
        q += strlen(q);
        memcpy(q, "protocol ", 10);
        q += 9;
        fmt_uint(q, PROTO_VERSION, 1);
    }
    if (screen_init() != 0) {
        if (use_file) filelink_close();
        else serial_close();
        Cconws("ADSB: ERR: 05 needs ST Low, Medium or High resolution.\r\n");
        return -1;
    }
    text_init(screen_back());
    mouse_init();
    render_layer(screen_back());
    rx_reset();
    link_init(&app.link, now());
    if (booted) link_heard(&app.link);   /* found before the map: no probing */

    while (!quit) {
        int i, n;
        /* One clock read per pass, used for every update and expiry in it */
        unsigned long t = now();

        unsigned long rx0 = t;
        int got = 0, reads;
        /* At most two buffers a pass: an update streams in for seconds at
         * 19200 baud, and reading until the line went quiet held the
         * mouse and the screen that long. A part of an update redraws
         * nothing until its update is complete. */
        for (reads = 0; reads < 2 && (n = link_read(buf, sizeof buf)) > 0; reads++)
            for (i = 0, got = 1; i < n;) {
                i += pp_feed_n(&rx, buf + i, (unsigned short)(n - i), t);
                while (pp_next(&rx)) {
                    unsigned long before = app.updates;
                    unsigned char type = pp_type(&rx);
                    app.last_rx = t;
                    app.frames++;
                    if (app.in_diag) dirty = 1;   /* its counters moved */
                    baud_mark = rx.skipped;
                    if (pp_version(&rx) == PROTO_VERSION) handle(type, pp_payload(&rx), pp_len(&rx), t);
                    else foreign(pp_version(&rx));
                    pp_consume(&rx);
                    if (type != F_AIRCRAFT2 || app.updates != before) dirty = 1;
                }
            }
        if (got) app.prof_rx = now() - rx0;
        pp_poll(&rx, t);
        if (link_poll(&app.link, t)) {
            /* Unanswered: look on the other port (the ESP32 is cabled to one) */
            if (app.link.hellos > 1 && !use_file) other_port();
            send0(CMD_HELLO);
        }
        baud_poll(t);
        if (dl.state == MD_LOADING) {
            mapdl_poll(&dl, t);
        } else if (dl.state == MD_DONE) {   /* the whole map is in: keep a copy */
            char *q = app.status.msg;
            if (mapdl_save(&dl) == 0) {
                memcpy(q, "Map kept in ", 12);
                mapdl_cache_name(&dl.want, q + 12);
            }
            memcpy(app.status.place, map.name, sizeof app.status.place);   /* the name comes last */
            dl.state = MD_IDLE;
            dirty = 1;
        } else if (dl.state == MD_FAILED) {
            dl.state = MD_IDLE;
            memcpy(app.status.msg, "ERR: 12 Map file damaged: part of the map is missing", 53);
            status_only = 1;
        }
        if (app.link.state == LK_OFFLINE && !app.offered) {
            app.offered = app.in_offer = 1;
            app.offer.count = 2;
            app.offer.sel = 0;
            dirty = 1;
        }

        if (t - last_second >= TICKS_PER_S) {
            last_second = t;
            if (app.demo) {
                demo_second(t);
                dirty = 1;
            }
            traffic_expire(&app.traffic, t);
            if (dl.state == MD_LOADING) dl_progress();
            update_status();
            if (app.status.age_s != last_age) status_only = 1;   /* just the seconds: the bar alone */
        }

        s = screen_back();
        quit = keys(s, &dirty, t) || (o->on_tick && o->on_tick(&app));
        if (!quit && mouse_poll(s)) dirty = 1;
        if (app.in_setup) {
            static unsigned long last_spin;
            if (t - last_spin >= TICKS_PER_S / 8) {   /* spinner and timeouts */
                last_spin = t;
                setup_tick(&app.setup, t);
                if (app.setup.state == SU_SCANNING || app.setup.state == SU_CONNECTING) dirty = 1;
            }
            if (app.setup.state == SU_DONE || app.setup.state == SU_CANCELLED) {
                app.setup_declined = app.setup.state == SU_CANCELLED;
                app.in_setup = 0;
                send0(CMD_GETCONFIG);
                dirty = 1;
            }
        }
        if (dirty && !quit) {
            unsigned long f0 = now();
            update_status();
            last_age = app.status.age_s;
            {   /* the selected aircraft, while it is still in the feed */
                const aircraft_t *sel = 0;
                short i;
                for (i = 0; app.selected && i < TRAFFIC_MAX && !sel; i++)
                    if (app.traffic.ac[i].icao == app.selected) sel = &app.traffic.ac[i];
                if (!sel) app.selected = app.follow = 0;
                if (sel && app.follow && near_edge(sel)) {   /* F: re-centre on it, not on every update */
                    go_to(s, sel->x, sel->y, app.range_dam);
                    app.follow_moves++;
                }
                /* Its path: from its trail when first selected, then each move */
                if (sel && sel->icao != path_icao) {
                    ac_path_start(&sel_path, sel);
                    ask_route(sel);
                }
                else if (sel) ac_path_add(&sel_path, sel->x, sel->y);
                path_icao = sel ? sel->icao : 0;
                panel_layer(s, sel, t);
                selected_ac = sel;
            }
            gfx_copy(s->base, (const unsigned char *)layer);
            /* The hovered aircraft again: traffic moves under a still mouse */
            app.hover = cursor_on ? ac_at(&app.traffic, &view, mouse.x, mouse.y) : 0;
            {   /* the whole map: red dots, no labels */
                int whole = mv_level(&view, &map) == ML_OVERVIEW;
                ac_draw_all(&app.traffic, &view, s, app.labels && !whole, whole, app.hover, selected_ac,
                            &sel_path, &sel_route, t);
            }
            if (!app.hover && app.hover_port[0]) {   /* the airport under the mouse, named */
                short x, y;
                char name[32];
                if (mv_airport_named(&view, &map, mouse.x, mouse.y, &x, &y, name))
                    ac_airport_label(&view, s, mv_x(&view, x), mv_y(&view, y), name);
            }
            app.drawn_at = t;
            status_draw(s, &app.status);
            if (app.in_setup) setup_draw(&app.setup, s);
            else if (app.in_settings) settings_draw(&app.settings, &app.config, s);
            else if (app.in_offer) draw_offer(s);
            else if (app.in_places) draw_places(s);
            else if (app.in_picker) draw_picker(s);
            else if (app.in_help) help_draw(s);
            else if (app.in_find) draw_find(s);
            else if (app.in_diag) draw_diag(s, t);
            app.frame_ticks = now() - f0;
            screen_flip();
            cursor_forget();   /* the old front is the next back buffer */
            if (cursor_on) cursor_draw(screen_front(), mouse.x, mouse.y);
            dirty = status_only = 0;
            if (o->on_frame && o->on_frame(&app)) quit = 1;
        } else if (status_only && !quit) {
            /* Only the data age moved: redraw the bar on the shown screen
             * (about 2 ticks) instead of a whole frame (about 35) */
            last_age = app.status.age_s;
            cursor_remove();
            status_draw(screen_front(), &app.status);
            cursor_forget();
            if (cursor_on) cursor_draw(screen_front(), mouse.x, mouse.y);
            status_only = 0;
        } else {
            Vsync();
        }
        /* The rest of the map, 8 KB (~0.4 s) a pass, after the frame: the
         * first one is not held up by it */
        if (map.fh >= 0) load_map(8192L);
        app.prof_pass = now() - t;
    }

    cursor_remove();
    mouse_exit();
    screen_exit();
    if (use_file) filelink_close();
    else serial_close();
    map_free(&map);
    return 0;
}
