#include "ui.h"

#include "gfx.h"
#include "rt.h"
#include "text.h"

short ui_line_height(void) { return text_height() + 2; }

static void fill(screen_t *s, short x, short y, short w, short h, short c)
{
    short r;
    for (r = 0; r < h; r++) gfx_hline(s, x, x + w - 1, y + r, c);
}

static void frame(screen_t *s, short x, short y, short w, short h, short c)
{
    gfx_hline(s, x, x + w - 1, y, c);
    gfx_hline(s, x, x + w - 1, y + h - 1, c);
    gfx_line(s, x, y, x, y + h - 1, c);
    gfx_line(s, x + w - 1, y, x + w - 1, y + h - 1, c);
}

short ui_box(screen_t *s, short x, short y, short w, short h, const char *title)
{
    short fg = screen_pen(C_STATUS), bg = screen_pen(C_BG), th = text_height();
    fill(s, x, y, w, h, bg);
    frame(s, x, y, w, h, fg);
    if (!title) return y + 4;
    text_draw(s, x + 6, y + 3, title, fg, TEXT_TRANSPARENT);
    gfx_hline(s, x, x + w - 1, y + th + 5, fg);
    return y + th + 8;
}

void ui_list_draw(screen_t *s, short x, short y, short w, const ui_list *l,
                  const char *const *items, const char *const *right)
{
    short fg = screen_pen(C_STATUS), bg = screen_pen(C_BG), lh = ui_line_height();
    short i;
    for (i = 0; i < l->rows && l->top + i < l->count; i++) {
        short n = l->top + i, ry = y + i * lh, ink = fg;
        if (n == l->sel) {
            fill(s, x, ry, w, lh, fg);
            ink = bg;
        }
        text_draw(s, x + 4, ry + 1, items[n], ink, TEXT_TRANSPARENT);
        if (right && right[n])
            text_draw(s, x + w - 4 - text_width(right[n]), ry + 1, right[n], ink, TEXT_TRANSPARENT);
    }
}

void ui_field_draw(screen_t *s, short x, short y, short w, const ui_field *f)
{
    short fg = screen_pen(C_STATUS), bg = screen_pen(C_BG), lh = ui_line_height();
    short room = (short)((w - 8) / TEXT_WIDTH) - 1, start, i;
    char shown[64];
    fill(s, x, y, w, lh + 2, bg);
    frame(s, x, y, w, lh + 2, fg);
    /* Show the tail when the text is longer than the field */
    start = f->len > room ? f->len - room : 0;
    for (i = 0; start + i < f->len; i++) shown[i] = f->masked ? '*' : f->text[start + i];
    shown[i++] = '_';
    shown[i] = 0;
    text_draw(s, x + 4, y + 2, shown, fg, TEXT_TRANSPARENT);
}

void ui_buttons_draw(screen_t *s, short x, short y, const ui_buttons *b,
                     const char *const *labels)
{
    short fg = screen_pen(C_STATUS), bg = screen_pen(C_BG), lh = ui_line_height();
    short i;
    for (i = 0; i < b->count; i++) {
        short w = text_width(labels[i]) + 16;
        if (i == b->sel) fill(s, x, y, w, lh + 2, fg);
        else frame(s, x, y, w, lh + 2, fg);
        text_draw(s, x + 8, y + 2, labels[i], i == b->sel ? bg : fg, TEXT_TRANSPARENT);
        x += w + 8;
    }
}

void ui_busy_draw(screen_t *s, short x, short y, short step)
{
    /* Offsets of a 6-pixel spoke at 0, 45, 90 ... 315 degrees */
    static const signed char d[8][2] = {{0, -6}, {4, -4}, {6, 0}, {4, 4},
                                        {0, 6},  {-4, 4}, {-6, 0}, {-4, -4}};
    short fg = screen_pen(C_STATUS), bg = screen_pen(C_BG), i;
    short ay = s->aspect_y;
    fill(s, x - 7, y - 7, 15, 15, bg);
    for (i = 0; i < 4; i++) {
        short k = (step + i) & 7;
        short c = i == 3 ? fg : screen_pen(C_LABEL);
        gfx_line(s, x, y, x + d[k][0], y + d[k][1] / ay, c);
    }
}
