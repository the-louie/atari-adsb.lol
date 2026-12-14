/* The Help overlay (B-120): key list and colour legend, in every resolution. */
#include "help.h"
#include "gfx.h"
#include "text.h"
#include "ui.h"

static const char *const keys[] = {
    "+ -    zoom in, out",
    "M      airports, other map",
    "P      choose a country",
    "L      all labels on, off",
    "D      link counters",
    "/      find an aircraft",
    "F      follow the selected one",
    "S  W   settings, WiFi",
    "Q Esc  quit",
    "Click  select; right: out",
};

static const struct { short colour; const char *text; } legend[] = {
    {C_AIRCRAFT, "aircraft, newest trail"},
    {C_GROUND, "on the ground, older trail"},
    {C_ALERT, "emergency"},
    {C_ROUTE, "route to the destination"},
};

#define NKEYS (short)(sizeof keys / sizeof keys[0])
#define NLEGEND (short)(sizeof legend / sizeof legend[0])

static void box_of(const screen_t *s, short *x, short *y, short *w, short *h)
{
    *w = s->width >= 640 ? 400 : 296;
    *h = (NKEYS + NLEGEND + 2) * ui_line_height() + text_height() + 16;
    *x = (s->width - *w) / 2;
    *y = (s->height - *h) / 2;
}

/* Top of the legend's first row: below the title (as ui_box) and the keys */
static short legend_top(short y)
{
    short lh = ui_line_height();
    return y + text_height() + 8 + NKEYS * lh + lh / 2;
}

void help_sample_at(const screen_t *s, short i, short *px, short *py)
{
    short x, y, w, h;
    box_of(s, &x, &y, &w, &h);
    *px = x + 16;
    *py = legend_top(y) + i * ui_line_height() + text_height() / 2;
}

short help_draw(screen_t *s)
{
    short lh = ui_line_height(), fg = screen_pen(C_STATUS);
    short x, y, w, h, cy, i;

    box_of(s, &x, &y, &w, &h);
    cy = ui_box(s, x, y, w, h, "Help");
    for (i = 0; i < NKEYS; i++, cy += lh) text_draw(s, x + 8, cy, keys[i], fg, TEXT_TRANSPARENT);
    cy = legend_top(y);
    for (i = 0; i < NLEGEND; i++, cy += lh) {   /* a sample stroke in the colour, then its meaning */
        short c = screen_pen(legend[i].colour), my = cy + text_height() / 2;
        gfx_box(s, x + 8, my - 1, x + 23, my, c);
        text_draw(s, x + 32, cy, legend[i].text, fg, TEXT_TRANSPARENT);
    }
    cy += lh / 2;
    text_draw(s, x + 8, cy, "Any key closes this.", fg, TEXT_TRANSPARENT);
    return h;
}
