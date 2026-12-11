#include "rt.h"
#include "setup.h"
#include "text.h"

void setup_draw(const setup_t *s, screen_t *scr)
{
    short lh = ui_line_height();
    short w = scr->width >= 640 ? 400 : 296, h = 13 * lh;
    short x = (scr->width - w) / 2, y = (scr->height - h) / 2, cy;
    short fg = screen_pen(C_STATUS);
    const setup_net *net = &s->nets[s->chosen];

    cy = ui_box(scr, x, y, w, h, "WiFi setup");
    switch (s->state) {
    case SU_SCANNING:
        text_draw(scr, x + 8, cy + lh, "Looking for networks...", fg, TEXT_TRANSPARENT);
        ui_busy_draw(scr, x + w / 2, cy + 4 * lh, s->step);
        break;
    case SU_LIST:
        ui_list_draw(scr, x + 4, cy, w - 8, &s->list, s->names, s->rights);
        text_draw(scr, x + 8, y + h - lh - 2, "Enter: choose  R: rescan  Esc: skip", fg,
                  TEXT_TRANSPARENT);
        break;
    case SU_PASSWORD:
        text_draw(scr, x + 8, cy + lh / 2, "Password for", fg, TEXT_TRANSPARENT);
        text_draw(scr, x + 8 + 13 * TEXT_WIDTH, cy + lh / 2, net->ssid, fg, TEXT_TRANSPARENT);
        ui_field_draw(scr, x + 8, cy + 2 * lh, w - 16, &s->pass);
        text_draw(scr, x + 8, y + h - lh - 2,
                  s->pass.len && s->pass.len < 8 ? "At least 8 characters"
                                                 : "Enter: connect  Tab: show  Esc: back",
                  fg, TEXT_TRANSPARENT);
        break;
    case SU_CONNECTING:
        text_draw(scr, x + 8, cy + lh, "Connecting to", fg, TEXT_TRANSPARENT);
        text_draw(scr, x + 8 + 14 * TEXT_WIDTH, cy + lh, net->ssid, fg, TEXT_TRANSPARENT);
        ui_busy_draw(scr, x + w / 2, cy + 4 * lh, s->step);
        break;
    case SU_RESULT: {
        /* Wrap the message at the box width */
        short room = (short)((w - 16) / TEXT_WIDTH), len = (short)strlen(s->message), i = 0, line = 0;
        char buf[72];
        while (i < len && line < 4) {
            short n = len - i > room ? room : len - i;
            if (i + n < len) {
                short b = n;
                while (b > 0 && s->message[i + b] != ' ') b--;
                if (b > 0) n = b;
            }
            memcpy(buf, s->message + i, n);
            buf[n] = 0;
            text_draw(scr, x + 8, cy + lh * (1 + line), buf, fg, TEXT_TRANSPARENT);
            i += n;
            while (s->message[i] == ' ') i++;
            line++;
        }
        text_draw(scr, x + 8, y + h - lh - 2, "Press a key", fg, TEXT_TRANSPARENT);
        break;
    }
    default:
        break;
    }
}
