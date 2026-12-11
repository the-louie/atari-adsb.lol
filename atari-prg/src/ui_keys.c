/* Key handling for ui.h widgets: pure logic, host-tested. */
#include "ui.h"

int ui_list_key(ui_list *l, ui_key k)
{
    if (k.ascii == KEY_ENTER) return l->count ? UI_ACCEPT : UI_NONE;
    if (k.ascii == KEY_ESC) return UI_CANCEL;
    if (!l->count) return UI_NONE;
    if (k.scan == SC_UP && l->sel > 0) l->sel--;
    else if (k.scan == SC_DOWN && l->sel < l->count - 1) l->sel++;
    else return UI_NONE;
    if (l->sel < l->top) l->top = l->sel;
    if (l->sel >= l->top + l->rows) l->top = l->sel - l->rows + 1;
    return UI_CHANGED;
}

int ui_field_key(ui_field *f, ui_key k)
{
    if (k.ascii == KEY_ENTER) return UI_ACCEPT;
    if (k.ascii == KEY_ESC) return UI_CANCEL;
    if (k.ascii == KEY_BS) {
        if (!f->len) return UI_NONE;
        f->text[--f->len] = 0;
        return UI_CHANGED;
    }
    /* Printable ASCII only: SSIDs and passphrases on the ESP32 side are
     * bytes, and the TOS keyboard gives us nothing else reliably. */
    if (k.ascii >= 32 && k.ascii < 127 && f->len < f->max && f->len < (short)sizeof f->text - 1) {
        f->text[f->len++] = (char)k.ascii;
        f->text[f->len] = 0;
        return UI_CHANGED;
    }
    return UI_NONE;
}

int ui_buttons_key(ui_buttons *b, ui_key k)
{
    if (k.ascii == KEY_ENTER) return UI_ACCEPT;
    if (k.ascii == KEY_ESC) return UI_CANCEL;
    if ((k.scan == SC_LEFT || (k.ascii == KEY_TAB && b->sel == b->count - 1)) && b->sel > 0) {
        b->sel = k.scan == SC_LEFT ? b->sel - 1 : 0;
        return UI_CHANGED;
    }
    if ((k.scan == SC_RIGHT || k.ascii == KEY_TAB) && b->sel < b->count - 1) {
        b->sel++;
        return UI_CHANGED;
    }
    return UI_NONE;
}
