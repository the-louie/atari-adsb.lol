#include "rt.h"
#include "settings.h"
#include "text.h"

static void row(screen_t *scr, short x, short y, const char *label, const char *value, short fg)
{
    text_draw(scr, x, y, label, fg, TEXT_TRANSPARENT);
    text_draw(scr, x + 10 * TEXT_WIDTH, y, value, fg, TEXT_TRANSPARENT);
}

void settings_draw(const settings_t *s, const esp_config *c, screen_t *scr)
{
    static const char *const labels[] = {"Change", "Forget", "Close"};
    static const char *const states[] = {"not set up", "connecting", "online", "fetch error"};
    short lh = ui_line_height();
    short w = scr->width >= 640 ? 400 : 296, h = 10 * lh;
    short x = (scr->width - w) / 2, y = (scr->height - h) / 2, cy;
    short fg = screen_pen(C_STATUS);
    char buf[40], *q;
    short i;

    cy = ui_box(scr, x, y, w, h, "Settings");
    if (!c->valid) {
        text_draw(scr, x + 8, cy + lh, "ERR: 04 No answer from the ESP32.", fg, TEXT_TRANSPARENT);
    } else {
        row(scr, x + 8, cy, "Network", c->ssid[0] ? c->ssid : "-", fg);
        row(scr, x + 8, cy + lh, "State", states[c->state >= 0 && c->state < 4 ? c->state : 0], fg);
        for (i = 0, q = buf; i < 4; i++) {
            q += fmt_uint(q, c->ip[i], 1);
            if (i < 3) *q++ = '.';
        }
        row(scr, x + 8, cy + 2 * lh, "Address", buf, fg);
        settings_deg(buf, c->lat6, 1);
        row(scr, x + 8, cy + 3 * lh, "Centre", buf, fg);
        settings_deg(buf, c->lon6, 0);
        row(scr, x + 8 + 10 * TEXT_WIDTH, cy + 4 * lh, "", buf, fg);
        q = buf + fmt_uint(buf, (unsigned long)(c->range_dam + 50) / 100, 1);
        memcpy(q, " km", 4);
        row(scr, x + 8, cy + 5 * lh, "Range", buf, fg);
    }
    if (s->port) row(scr, x + 8, cy + 6 * lh, "Port", s->port, fg);
    ui_buttons_draw(scr, x + 8, y + h - lh - 8, &s->buttons, labels);
    if (s->confirm)
        text_draw(scr, x + 8, y + h - 2 * lh - 10, "Enter again to forget the network", fg,
                  TEXT_TRANSPARENT);
}
