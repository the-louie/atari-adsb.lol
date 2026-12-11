#include "settings.h"

#include "proto.h"
#include "rt.h"

int settings_parse(esp_config *c, const unsigned char *p, unsigned short len)
{
    unsigned short n;
    if (len < 16) return -1;
    c->state = p[0];
    c->lat6 = rd32s(p + 1);
    c->lon6 = rd32s(p + 5);
    c->range_dam = rd16(p + 9);
    memcpy(c->ip, p + 11, 4);
    n = p[15];
    if (n > 32) n = 32;
    if (16 + n > len) n = len - 16;
    memcpy(c->ssid, p + 16, n);
    c->ssid[n] = 0;
    c->area_km = 16 + n + 2 <= len ? rd16(p + 16 + n) : 0;
    c->valid = 1;
    return 0;
}

void settings_deg(char *buf, long v6, int lat)
{
    unsigned long a = (unsigned long)(v6 < 0 ? -v6 : v6);
    unsigned long whole = a / 1000000UL, frac = (a % 1000000UL + 50) / 100;
    int n;
    if (frac >= 10000) {   /* rounding carried into the whole degrees */
        whole++;
        frac -= 10000;
    }
    n = fmt_uint(buf, whole, 1);
    buf[n++] = '.';
    n += fmt_uint(buf + n, frac, 4);
    buf[n++] = ' ';
    buf[n++] = lat ? (v6 < 0 ? 'S' : 'N') : (v6 < 0 ? 'W' : 'E');
    buf[n] = 0;
}

void settings_open(settings_t *s)
{
    s->buttons.count = 3;
    s->buttons.sel = 2;   /* Close: the harmless default */
    s->confirm = 0;
    s->port = 0;
}

int settings_key(settings_t *s, ui_key k)
{
    int r = ui_buttons_key(&s->buttons, k);
    if (r == UI_CHANGED) s->confirm = 0;
    if (r == UI_CANCEL) return SET_CLOSE;
    if (r != UI_ACCEPT) return SET_NONE;
    switch (s->buttons.sel) {
    case 0: return SET_CHANGE;
    case 1:
        if (!s->confirm) {
            s->confirm = 1;
            return SET_NONE;
        }
        return SET_FORGET;
    default: return SET_CLOSE;
    }
}
