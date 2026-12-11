/* gfx.c in each resolution: a background clear, a star of lines through
 * all octants, spans that start and end mid-group, and corner pixels.
 * t_gfx.check redraws the same scene with tools/raster.py and compares
 * the dump pixel for pixel. Keep the scene in sync with that script. */
#include "dump.h"
#include "gfx.h"
#include "testlib.h"

int main(void)
{
    screen_t *s;
    short maxc, bg, cx, cy, i, c;

    t_open();
    t_check(screen_init() == 0);
    s = screen_back();
    maxc = (short)((1 << s->planes) - 1);
    bg = maxc > 1 ? 2 : 0;
    gfx_clear(s, bg);

    cx = s->width / 2;
    cy = s->height / 2;
    for (i = 0, c = 1; i < 16; i++, c = c % maxc + 1) {
        short x = i < 8 ? (short)(i * (s->width - 1) / 7) : (short)((15 - i) * (s->width - 1) / 7);
        short y = i < 8 ? 0 : (short)(s->height - 1);
        gfx_line(s, cx, cy, x, y, c == bg ? maxc : c);
    }
    gfx_line(s, 0, 0, s->width - 1, s->height - 1, maxc);
    gfx_line(s, 5, 7, 5, 7, 1);                      /* single point */
    gfx_line(s, 300, 20, 3, 21, 1);                  /* nearly flat, right to left */

    gfx_hline(s, 3, 12, 30, 1);                      /* inside one group */
    gfx_hline(s, 13, 50, 32, maxc);                  /* across groups */
    gfx_hline(s, 60, 60, 34, 1);                     /* one pixel */
    gfx_hline(s, -40, 20, 36, 1);                    /* trimmed left */
    gfx_hline(s, s->width - 20, s->width + 40, 38, 1);  /* trimmed right */
    gfx_hline(s, 100, 64, 40, 0);                    /* reversed, colour 0 */
    gfx_line_or(s, 200, 100, 150, 180, maxc);         /* OR-only: all planes */
    gfx_line_or(s, 10, 190, 60, 150, 1);             /* OR-only: one plane */

    gfx_pixel(s, 0, s->height - 1, 1);
    gfx_pixel(s, s->width - 1, 0, 1);
    gfx_pixel(s, -1, 5, 1);                          /* ignored */
    gfx_line(s, -1, 0, 10, 10, 1);                   /* ignored: not clipped */

    screen_flip();
    t_check(dump_screen("C:\\SCREEN.BIN") == 0);
    screen_exit();
    return t_done();
}
