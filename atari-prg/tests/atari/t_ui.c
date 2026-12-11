/* ui.c drawing in each resolution: a titled box with a scrolled list
 * (selection inverted, right-aligned column), a masked field showing only
 * its tail, a button row and the busy spinner. t_ui.check redraws it with
 * tools/sceneref.py; keep the two in sync. */
#include "dump.h"
#include "fontdump.h"
#include "gfx.h"
#include "rt.h"
#include "testlib.h"
#include "text.h"
#include "ui.h"

int main(void)
{
    static const char *const items[] = {"Hemma", "Grannen 5G", "Office-WPA3", "Cafe Gratis"};
    static const char *const right[] = {"-48", "-71 WPA3", 0, "open"};
    static const char *const btn[] = {"Connect", "Cancel"};
    screen_t *s;
    ui_list l = {4, 2, 1, 2};
    ui_field f;
    ui_buttons b = {2, 0};
    short y, lh, w;

    t_open();
    t_check(screen_init() == 0);
    s = screen_back();
    t_check(text_init(s) == 0);
    lh = ui_line_height();
    w = s->width - 40;
    gfx_clear(s, 1);

    y = ui_box(s, 20, 10, w, s->height - 30, "WiFi networks");
    ui_list_draw(s, 24, y, w - 8, &l, items, right);
    memset(&f, 0, sizeof f);
    memcpy(f.text, "correct horse battery staple and more", 38);
    f.len = 37;
    f.max = 63;
    f.masked = 1;
    ui_field_draw(s, 24, y + 2 * lh + 6, 120, &f);
    f.masked = 0;
    ui_field_draw(s, 24, y + 3 * lh + 14, 120, &f);
    ui_buttons_draw(s, 24, y + 4 * lh + 22, &b, btn);
    ui_busy_draw(s, s->width - 40, 30, 3);

    dump_font();
    screen_flip();
    t_check(dump_screen("C:\\SCREEN.BIN") == 0);
    screen_exit();
    return t_done();
}
