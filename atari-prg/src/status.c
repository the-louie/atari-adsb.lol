#include "status.h"

#include "gfx.h"
#include "rt.h"
#include "text.h"

/* Errors by their docs/errors.md id: 01 no ESP32, 20 feed error */
static const char *const link_names[] = {"ERR: 01", "NO WIFI", "CONNECTING", "ONLINE",
                                         "ERR: 20", "DEMO"};

short status_height(void) { return text_height() + 2; }

static char *put(char *p, const char *s)
{
    while (*s) *p++ = *s++;
    return p;
}

void status_right(const status_t *st, char *buf)
{
    char *p = buf;
    char num[12];
    if (st->zoom[0]) {
        p = put(p, "Z");
        p = put(p, st->zoom);
        p = put(p, "  ");
    }
    if (st->link == LINK_ONLINE || st->link == LINK_FEEDERR || st->link == LINK_DEMO) {
        fmt_uint(num, (unsigned long)(st->aircraft < 0 ? 0 : st->aircraft), 1);
        p = put(p, num);
        p = put(p, " AC  ");
        if (st->age_s >= 0) {
            if (st->age_s > 999) {
                p = put(p, ">999s  ");
            } else {
                fmt_uint(num, (unsigned long)st->age_s, 1);
                p = put(p, num);
                p = put(p, "s  ");
            }
        }
    }
    if (st->link == LINK_ONLINE) {   /* a live feed shows as motion */
        *p++ = "|/-\\"[st->spin & 3];
    } else {
        p = put(p, link_names[st->link < 0 || st->link > LINK_DEMO ? 0 : st->link]);
    }
    *p = 0;
}

void status_draw(screen_t *s, const status_t *st)
{
    short h = status_height(), y = s->height - h;
    short fg = screen_pen(C_STATUS), bg = screen_pen(C_BG);
    short rx, room, n;
    char right[40], left[65];

    /* One box, then text ORed onto it (the background is colour 0 in every
     * resolution, so ORing gives the same pixels, on text.c's fast path) */
    gfx_box(s, 0, y + 1, s->width - 1, s->height - 1, bg);
    gfx_box(s, 0, y, s->width - 1, y, screen_pen(C_LABEL));

    status_right(st, right);
    rx = s->width - text_width(right) - 4;
    text_draw(s, rx, y + 2, right, fg, bg ? TEXT_TRANSPARENT : TEXT_OR);

    /* The message gets whatever is left, cut at a character boundary. */
    room = (short)((rx - 4 - 8) / TEXT_WIDTH);
    {
        const char *m = st->msg[0] ? st->msg : st->place;
        for (n = 0; m[n] && n < room && n < 64; n++) left[n] = m[n];
    }
    left[n] = 0;
    text_draw(s, 4, y + 2, left, fg, bg ? TEXT_TRANSPARENT : TEXT_OR);
}
