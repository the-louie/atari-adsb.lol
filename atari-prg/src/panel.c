#include "panel.h"

#include "gfx.h"
#include "rt.h"
#include "text.h"

short panel_width(const screen_t *s) { return s->width >> 2; }

void panel_draw(screen_t *s, short height)
{
    short w = panel_width(s);
    gfx_box(s, 0, 0, w - 2, height - 1, screen_pen(C_BOX));
    gfx_box(s, w - 1, 0, w - 1, height - 1, screen_pen(C_LABEL));
}

/* "Name  123" into buf, the number right-aligned to `cols` characters */
static void counted(char *buf, const char *name, unsigned long n, short cols)
{
    char num[11];
    short k = (short)strlen(name), d = (short)fmt_uint(num, n, 1);
    memcpy(buf, name, (unsigned long)k);
    while (k < cols - d) buf[k++] = ' ';
    memcpy(buf + k, num, (unsigned long)d + 1);
}

/* One aircraft's row: callsign (or hex) in 8, then the type in 5 when
 * cols >= 17, flight level (or GND) in 3, the speed in knots in 4 when
 * cols >= 21 */
static void row(char *buf, const aircraft_t *a, short cols)
{
    static const char hex[] = "0123456789ABCDEF";
    short k = 0, i;
    if (a->callsign[0]) {
        for (i = 0; a->callsign[i]; i++) buf[k++] = a->callsign[i];
    } else {
        for (i = 20; i >= 0; i -= 4) buf[k++] = hex[(a->icao >> i) & 15];
    }
    while (k < 8) buf[k++] = ' ';
    if (cols >= 17) {
        for (i = 0; a->type[i]; i++) buf[k++] = a->type[i];
        while (k < 13) buf[k++] = ' ';
    }
    if (a->flags & AF_GROUND) {
        memcpy(buf + k, "GND", 3);
    } else {
        long fl = ((long)a->alt * 25 + 50) / 100;
        fmt_uint(buf + k, (unsigned long)(fl < 0 ? 0 : fl > 999 ? 999 : fl), 3);
    }
    k += 3;
    if (cols >= 21) {
        buf[k++] = ' ';
        k += (short)fmt_uint(buf + k, (unsigned long)a->gs * 4, 3);
    }
    buf[k] = 0;
}

#define PANEL_ROWS 12   /* "a lot less" than adsb.lol's list, and ~1 tick a row */

void panel_airspace(screen_t *s, short height, const traffic_t *t, const mapview_t *v)
{
    const aircraft_t *top[PANEL_ROWS];
    short w = panel_width(s), lh, cols, y, i, j, n = 0, rows, in_view = 0;
    short fg = screen_pen(C_LABEL), dim = screen_pen(C_GROUND);
    char buf[32];
    short x;
    text_small(1);
    lh = text_height() + 1;
    x = text_cell() == 8 ? 8 : 3;   /* 8-wide glyphs at a byte take text.c's fastest path */
    cols = (short)((w - x - 3) / text_cell());
    if (cols > 26) cols = 26;
    y = 3;
    text_draw(s, x, y, "AIRSPACE", fg, TEXT_OR);
    y += lh + 3;
    /* The rows that fit, highest first, of what is in view */
    rows = (short)((height - (y + 4 * lh + 6)) / lh);
    if (rows > PANEL_ROWS) rows = PANEL_ROWS;
    for (i = 0; i < TRAFFIC_MAX; i++) {
        const aircraft_t *a = &t->ac[i];
        short alt;
        if (!a->icao || a->x < v->clip.x0 || a->x > v->clip.x1 || a->y < v->clip.y0 || a->y > v->clip.y1)
            continue;
        in_view++;
        alt = a->flags & AF_GROUND ? -32768 : a->alt;
        for (j = n; j > 0 && (top[j - 1]->flags & AF_GROUND ? -32768 : top[j - 1]->alt) < alt; j--)
            if (j < rows) top[j] = top[j - 1];
        if (j < rows) {
            top[j] = a;
            if (n < rows) n++;
        }
    }
    /* White text ORed in: in ST Low that is the label plane alone over the
     * box colour, 4x cheaper than all four planes */
    counted(buf, "In feed", (unsigned long)t->count, cols);
    text_draw(s, x, y, buf, fg, TEXT_OR);
    y += lh;
    counted(buf, "In view", (unsigned long)in_view, cols);
    text_draw(s, x, y, buf, fg, TEXT_OR);
    y += lh + 3;
    gfx_box(s, 2, y, w - 4, y, dim);
    y += 3;
    text_draw(s, x, y, cols >= 21 ? "FLIGHT  TYPE  FL  KT" : cols >= 17 ? "FLIGHT  TYPE  FL" : "FLIGHT   FL",
              fg, TEXT_OR);
    y += lh;
    for (i = 0; i < n; i++, y += lh) {
        row(buf, top[i], cols);
        if (top[i]->flags & AF_EMERGENCY) text_draw(s, x, y, buf, screen_pen(C_ALERT), TEXT_TRANSPARENT);
        else text_draw(s, x, y, buf, fg, TEXT_OR);
    }
    text_small(0);
}

/* Integer square root (distances; no floats on the Atari) */
static unsigned long isqrt(unsigned long v)
{
    unsigned long r = 0, bit = 1UL << 30;
    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

/* "Label    value" with the value right-aligned to cols */
static void field(char *buf, const char *name, const char *value, short cols)
{
    short k = (short)strlen(name), n = (short)strlen(value);
    memcpy(buf, name, (unsigned long)k);
    while (k < cols - n) buf[k++] = ' ';
    memcpy(buf + k, value, (unsigned long)n + 1);
}

/* 59.648N from degrees * 1e6 */
static void degrees(char *buf, long v6, char pos, char neg)
{
    unsigned long a = (unsigned long)(v6 < 0 ? -v6 : v6), milli = (a + 500) / 1000;
    short k = (short)fmt_uint(buf, milli / 1000, 1);
    buf[k++] = '.';
    k += (short)fmt_uint(buf + k, milli % 1000, 3);
    buf[k++] = v6 < 0 ? neg : pos;
    buf[k] = 0;
}

void panel_close_box(const screen_t *s, short *x0, short *y0, short *x1, short *y1)
{
    short w = panel_width(s);
    text_small(1);
    *x0 = w - text_cell() - 7;   /* the X with a few pixels round it */
    *y0 = 0;
    *x1 = w - 2;
    *y1 = text_height() + 6;
    text_small(0);
}

void panel_details(screen_t *s, short height, const aircraft_t *a, const mapview_t *v,
                   unsigned short unit_m, unsigned long now, const char *from, const char *to)
{
    static const char hexd[] = "0123456789ABCDEF";
    short w = panel_width(s), lh, cols, x, y, i;
    short fg = screen_pen(C_LABEL);
    char buf[32], val[16];
    text_small(1);
    lh = text_height() + 1;
    x = text_cell() == 8 ? 8 : 3;
    cols = (short)((w - x - 3) / text_cell());
    if (cols > 26) cols = 26;
    (void)height;
    y = 3;
    for (i = 0; i < 6; i++) val[i] = hexd[(a->icao >> (20 - 4 * i)) & 15];
    val[6] = 0;
    text_draw(s, x, y, a->callsign[0] ? a->callsign : val, fg, TEXT_OR);
    text_draw(s, w - text_cell() - 4, y, "X", fg, TEXT_OR);   /* closes the pane */
    y += lh + 3;
    gfx_box(s, 2, y, w - 4, y, screen_pen(C_GROUND));
    y += 3;
#define LINE(name) (field(buf, name, val, cols), text_draw(s, x, y, buf, fg, TEXT_OR), y += lh)
    /* The route: "???" while unknown or not answered yet (user, 2026-09-26) */
    memcpy(val, from[0] && to[0] ? from : "???", 5);
    LINE("From");
    memcpy(val, from[0] && to[0] ? to : "???", 5);
    LINE("To");
    for (i = 0; i < 6; i++) val[i] = hexd[(a->icao >> (20 - 4 * i)) & 15];
    val[6] = 0;
    LINE("Hex");
    memcpy(val, a->type[0] ? a->type : "-", 5);
    LINE("Type");
    if (a->reg[0]) {
        memcpy(val, a->reg, 9);
        LINE("Reg");
    }
    if (a->squawk != 0xffff) {
        fmt_uint(val, a->squawk, 4);
        LINE("Squawk");
    }
    if (a->flags & AF_GROUND) {
        memcpy(val, "GND", 4);
    } else {
        long ft = ((long)a->alt * 25 + 50) / 100 * 100;
        i = (short)fmt_uint(val, (unsigned long)(ft < 0 ? 0 : ft), 1);
        memcpy(val + i, "ft", 3);
    }
    LINE("Alt");
    val[0] = a->vrate < 0 ? '-' : a->vrate > 0 ? '+' : ' ';
    i = (short)fmt_uint(val + 1, (unsigned long)(a->vrate < 0 ? -a->vrate : a->vrate) * 100, 1);
    memcpy(val + 1 + i, "fpm", 4);
    LINE("V/S");
    i = (short)fmt_uint(val, (unsigned long)a->gs * 4, 1);
    memcpy(val + i, "kt", 3);
    LINE("Speed");
    i = (short)fmt_uint(val, ((unsigned long)a->track * 360 + 128) / 256 % 360, 3);
    val[i] = (char)0xf8;   /* the degree sign in the Atari character set */
    val[i + 1] = 0;
    LINE("Track");
    if (a->has_ll) {
        degrees(val, a->lat6, 'N', 'S');
        LINE("Lat");
        degrees(val, a->lon6, 'E', 'W');
        LINE("Lon");
    }
    {
        long dx = (long)a->x - v->cx, dy = (long)a->y - v->cy;
        unsigned long d = isqrt((unsigned long)(dx * dx + dy * dy));
        i = (short)fmt_uint(val, (d * unit_m + 500) / 1000, 1);
        memcpy(val + i, "km", 3);
        LINE("Dist");
    }
    i = (short)fmt_uint(val, (now - a->seen) / 200, 1);
    val[i] = 's';
    val[i + 1] = 0;
    LINE("Seen");
    if (a->flags & (AF_EMERGENCY | AF_MLAT)) {
        text_draw(s, x, y, a->flags & AF_EMERGENCY ? "EMERGENCY" : "MLAT",
                  a->flags & AF_EMERGENCY ? screen_pen(C_ALERT) : fg,
                  a->flags & AF_EMERGENCY ? TEXT_TRANSPARENT : TEXT_OR);
    }
#undef LINE
    text_small(0);
}
