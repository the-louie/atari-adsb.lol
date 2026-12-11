#include "setup.h"

#include "proto.h"
#include "rt.h"

#define WIFI_OK 0

static void scan(setup_t *s, unsigned long now)
{
    s->state = SU_SCANNING;
    s->deadline = now + SETUP_SCAN_TIMEOUT;
    s->send(CMD_SCAN, 0, 0);
}

void setup_begin(setup_t *s, unsigned long now)
{
    void (*send)(unsigned char, const unsigned char *, unsigned short) = s->send;
    memset(s, 0, sizeof *s);
    s->send = send;
    scan(s, now);
}

static void result(setup_t *s, int ok, const char *msg, unsigned short n)
{
    if (n > sizeof s->message - 1) n = sizeof s->message - 1;
    memcpy(s->message, msg, n);
    s->message[n] = 0;
    s->ok = ok;
    s->state = SU_RESULT;
}

static void say(setup_t *s, int ok, const char *msg) { result(s, ok, msg, (unsigned short)strlen(msg)); }

static void parse_scan(setup_t *s, const unsigned char *p, unsigned short len)
{
    unsigned short i = 1;
    short n = len ? p[0] : 0, k;
    s->list.count = 0;
    for (k = 0; k < n && k < SETUP_MAX_NETS && i + 3 <= len; k++) {
        setup_net *net = &s->nets[s->list.count];
        unsigned char sl = p[i + 2];
        char *r = net->right;
        if (!sl || sl > 32 || i + 3 + sl > len) break;
        net->rssi = (signed char)p[i];
        net->flags = p[i + 1];
        memcpy(net->ssid, p + i + 3, sl);
        net->ssid[sl] = 0;
        *r++ = '-';
        r += fmt_uint(r, (unsigned long)(net->rssi < 0 ? -net->rssi : net->rssi), 1);
        if (net->flags & 2) memcpy(r, " WPA3", 6);
        else if (!(net->flags & 1)) memcpy(r, " open", 6);
        s->names[s->list.count] = net->ssid;
        s->rights[s->list.count] = net->right;
        s->list.count++;
        i += 3 + sl;
    }
    s->list.sel = s->list.top = 0;
    s->list.rows = 8;
}

static void connect(setup_t *s, unsigned long now)
{
    unsigned char buf[1 + 32 + 1 + 63];
    const setup_net *net = &s->nets[s->chosen];
    unsigned short sl = (unsigned short)strlen(net->ssid), pl = (unsigned short)s->pass.len;
    buf[0] = (unsigned char)sl;
    memcpy(buf + 1, net->ssid, sl);
    buf[1 + sl] = (unsigned char)pl;
    memcpy(buf + 2 + sl, s->pass.text, pl);
    s->send(CMD_CONNECT, buf, 2 + sl + pl);
    s->state = SU_CONNECTING;
    s->deadline = now + SETUP_CONNECT_TIMEOUT;
    /* The password is not kept once it has been sent */
    memset(s->pass.text, 0, sizeof s->pass.text);
    s->pass.len = 0;
}

void setup_on_frame(setup_t *s, unsigned char type, const unsigned char *p, unsigned short len,
                    unsigned long now)
{
    (void)now;
    if (type == F_SCAN_RESULT && s->state == SU_SCANNING) {
        parse_scan(s, p, len);
        if (s->list.count) s->state = SU_LIST;
        else say(s, 0, "No networks found. Press a key to scan again.");
    } else if (type == F_WIFI_RESULT && s->state == SU_CONNECTING && len >= 5) {
        if (p[0] == WIFI_OK) {
            char ip[40], *q = ip;
            short i;
            memcpy(q, "Connected. Address ", 19);
            q += 19;
            for (i = 1; i <= 4; i++) {
                q += fmt_uint(q, p[i], 1);
                if (i < 4) *q++ = '.';
            }
            result(s, 1, ip, (unsigned short)(q - ip));
        } else {   /* "ERR: 31 Wrong password": the id by status, the ESP32's detail */
            static const char *const ids[] = {"ERR: 31 ", "ERR: 32 ", "ERR: 33 ", "ERR: 34 "};
            char msg[80];
            unsigned short n = len - 5;
            memcpy(msg, ids[p[0] >= 1 && p[0] <= 4 ? p[0] - 1 : 3], 8);   /* 1 password .. 4 other */
            if (!n) {
                memcpy(msg + 8, "Could not connect.", 18);
                n = 18;
            }
            if (n > sizeof msg - 8) n = sizeof msg - 8;
            if (len > 5) memcpy(msg + 8, p + 5, n);
            result(s, 0, msg, (unsigned short)(8 + n));
        }
    }
}

void setup_key(setup_t *s, ui_key k, unsigned long now)
{
    switch (s->state) {
    case SU_LIST: {
        int r;
        if (k.ascii == 'r' || k.ascii == 'R') {
            scan(s, now);
            return;
        }
        r = ui_list_key(&s->list, k);
        if (r == UI_CANCEL) {
            s->state = SU_CANCELLED;
        } else if (r == UI_ACCEPT) {
            s->chosen = s->list.sel;
            if (s->nets[s->chosen].flags & 2) {
                say(s, 0, "ERR: 35 WPA3-only networks are not supported.");
            } else if (!(s->nets[s->chosen].flags & 1)) {
                s->pass.len = 0;
                connect(s, now);
            } else {
                memset(&s->pass, 0, sizeof s->pass);
                s->pass.max = 63;
                s->pass.masked = 1;
                s->state = SU_PASSWORD;
            }
        }
        break;
    }
    case SU_PASSWORD: {
        int r;
        if (k.ascii == KEY_TAB) {   /* show / hide what was typed */
            s->pass.masked = !s->pass.masked;
            return;
        }
        r = ui_field_key(&s->pass, k);
        if (r == UI_CANCEL) {
            memset(s->pass.text, 0, sizeof s->pass.text);
            s->pass.len = 0;
            s->state = SU_LIST;
        } else if (r == UI_ACCEPT && s->pass.len >= 8) {
            connect(s, now);
        }
        break;
    }
    case SU_RESULT:
        if (s->ok) s->state = SU_DONE;
        else if (s->list.count) s->state = SU_LIST;
        else scan(s, now);
        break;
    case SU_SCANNING:
    case SU_CONNECTING:
        if (k.ascii == KEY_ESC) s->state = SU_CANCELLED;
        break;
    default:
        break;
    }
}

void setup_tick(setup_t *s, unsigned long now)
{
    s->step = (short)((s->step + 1) & 7);
    if ((s->state == SU_SCANNING || s->state == SU_CONNECTING) && (long)(now - s->deadline) > 0) {
        say(s, 0, s->state == SU_SCANNING ? "ERR: 36 The ESP32 did not answer the scan."
                                          : "ERR: 37 The ESP32 did not report a result.");
    }
}
