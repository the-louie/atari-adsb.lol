/* text.c in each resolution: strings at group-aligned, odd and
 * group-straddling x, clipped at every edge, transparent and opaque.
 * The small font too (6x6 or 8x8), at odd x and the edges. The fonts are
 * written to FONT.BIN and SMALL.BIN so t_text.check can render the same
 * strings on the host. Keep the scene in sync with that script. */
#include "dump.h"
#include "fontdump.h"
#include "gfx.h"
#include "rt.h"
#include "text.h"
#include "testlib.h"

int main(void)
{
    screen_t *s;
    short maxc, h;

    t_open();
    t_check(screen_init() == 0);
    s = screen_back();
    t_check(text_init(s) == 0);
    h = text_height();
    t_check(h == (s->rez == REZ_HIGH ? 16 : 8));
    maxc = (short)((1 << s->planes) - 1);

    dump_font();

    gfx_clear(s, 0);
    gfx_hline(s, 0, s->width - 1, 60, 1);        /* stripe under opaque text */
    text_draw(s, 0, 0, "SAS1432 FL360", 1, TEXT_TRANSPARENT);
    text_draw(s, 3, 20, "Hej! g~{}", maxc, TEXT_TRANSPARENT);
    text_draw(s, 13, 40, "abc 123", 1, TEXT_TRANSPARENT);
    text_draw(s, 21, 56, "OPAQUE", maxc, 0);
    text_draw(s, -5, 80, "LEFT", 1, TEXT_TRANSPARENT);
    text_draw(s, s->width - 12, 80, "RIGHT", 1, maxc);
    text_draw(s, 40, -3, "TOP", 1, TEXT_TRANSPARENT);
    text_draw(s, 40, s->height - 5, "BOTTOM", 1, TEXT_TRANSPARENT);
    text_draw(s, 100, 100, "\x01\x7f\xe9", 1, TEXT_TRANSPARENT);
    t_check(text_width("SAS1432") == 56);

    text_small(1);
    t_check(text_height() == (s->rez == REZ_HIGH ? 8 : 6));
    t_check(text_width("SAS1432") == 7 * text_cell());
    text_draw(s, 3, 120, "SAS1432 FL360 g~", 1, TEXT_TRANSPARENT);
    text_draw(s, 17, 130, "OPAQUE", maxc, 0);
    text_draw(s, 32, 140, "ORED", maxc, TEXT_OR);
    text_draw(s, -4, 150, "LEFT", 1, TEXT_TRANSPARENT);
    text_draw(s, s->width - 10, 150, "RIGHT", 1, maxc);
    text_draw(s, 60, s->height - 3, "BOTTOM", 1, TEXT_TRANSPARENT);
    text_small(0);
    t_check(text_height() == h);

    screen_flip();
    t_check(dump_screen("C:\\SCREEN.BIN") == 0);
    screen_exit();
    return t_done();
}
