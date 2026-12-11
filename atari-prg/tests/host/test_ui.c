/* ui_keys.c on the host: list navigation and scrolling, field editing
 * with its limit, and the button row. Drawing is checked by t_ui. */
#include <string.h>

#include "../../src/ui_keys.c"
#include "check.h"

static ui_key key(unsigned char ascii, unsigned char scan)
{
    ui_key k;
    k.ascii = ascii;
    k.scan = scan;
    return k;
}
#define UP key(0, SC_UP)
#define DOWN key(0, SC_DOWN)
#define LEFT key(0, SC_LEFT)
#define RIGHT key(0, SC_RIGHT)

int main(void)
{
    ui_list l = {5, 0, 0, 3};
    ui_field f;
    ui_buttons b = {3, 0};
    int i;

    CHECK(ui_key_from(0x001c000dL).ascii == KEY_ENTER && ui_key_from(0x001c000dL).scan == 0x1c);

    CHECK(ui_list_key(&l, UP) == UI_NONE && l.sel == 0);
    CHECK(ui_list_key(&l, DOWN) == UI_CHANGED && l.sel == 1 && l.top == 0);
    ui_list_key(&l, DOWN);
    CHECK(ui_list_key(&l, DOWN) == UI_CHANGED && l.sel == 3 && l.top == 1);   /* scrolled */
    ui_list_key(&l, DOWN);
    CHECK(ui_list_key(&l, DOWN) == UI_NONE && l.sel == 4 && l.top == 2);
    for (i = 0; i < 4; i++) ui_list_key(&l, UP);
    CHECK(l.sel == 0 && l.top == 0);
    CHECK(ui_list_key(&l, key(KEY_ENTER, 0x1c)) == UI_ACCEPT);
    CHECK(ui_list_key(&l, key(KEY_ESC, 1)) == UI_CANCEL);
    l.count = 0;
    CHECK(ui_list_key(&l, key(KEY_ENTER, 0x1c)) == UI_NONE);

    memset(&f, 0, sizeof f);
    f.max = 8;
    for (i = 0; i < 10; i++) ui_field_key(&f, key((unsigned char)('a' + i), 0));
    CHECK(f.len == 8 && strcmp(f.text, "abcdefgh") == 0);
    CHECK(ui_field_key(&f, key(KEY_BS, 0x0e)) == UI_CHANGED && strcmp(f.text, "abcdefg") == 0);
    CHECK(ui_field_key(&f, key(0x81, 0)) == UI_NONE);     /* not printable ASCII */
    CHECK(ui_field_key(&f, key(' ', 0x39)) == UI_CHANGED && f.len == 8);
    while (f.len) ui_field_key(&f, key(KEY_BS, 0x0e));
    CHECK(ui_field_key(&f, key(KEY_BS, 0x0e)) == UI_NONE && f.text[0] == 0);
    CHECK(ui_field_key(&f, key(KEY_ENTER, 0x1c)) == UI_ACCEPT);

    CHECK(ui_buttons_key(&b, LEFT) == UI_NONE && b.sel == 0);
    CHECK(ui_buttons_key(&b, RIGHT) == UI_CHANGED && b.sel == 1);
    CHECK(ui_buttons_key(&b, key(KEY_TAB, 0x0f)) == UI_CHANGED && b.sel == 2);
    CHECK(ui_buttons_key(&b, key(KEY_TAB, 0x0f)) == UI_CHANGED && b.sel == 0);  /* wraps */
    CHECK(ui_buttons_key(&b, key(KEY_ESC, 1)) == UI_CANCEL);
    return CHECK_DONE();
}
