/* Screen dump round trip: poke known pixels straight into the planar
 * framebuffer, dump, and let t_dump.check decode them on the host. */
#include "dump.h"
#include "screen.h"
#include "testlib.h"

/* Pixel (x, y) to colour c, written word by word here so this test does
 * not depend on the drawing code it will later be used to check. */
static void poke(screen_t *s, int x, int y, int c)
{
    unsigned short *w = (unsigned short *)(s->base + (long)y * s->line_bytes) +
                        (x >> 4) * s->planes;
    unsigned short bit = 0x8000 >> (x & 15);
    int p;
    for (p = 0; p < s->planes; p++) {
        if (c & (1 << p)) w[p] |= bit;
        else w[p] &= ~bit;
    }
}

int main(void)
{
    screen_t *s;
    int maxc;

    t_open();
    t_check(screen_init() == 0);
    s = screen_back();
    maxc = (1 << s->planes) - 1;
    poke(s, 0, 0, 1);
    poke(s, 17, 5, 5 & maxc);
    poke(s, s->width - 1, s->height - 1, maxc);
    poke(s, 100, 150, 3 & maxc);
    screen_flip();
    t_check(dump_screen("C:\\SCREEN.BIN") == 0);
    screen_exit();
    return t_done();
}
