/* screen.c in each resolution: geometry, 256-byte-aligned buffers, flips
 * that really move the shifter's base, and a clean restore on exit. */
#include "screen.h"
#include "testlib.h"

static short pal_before[16];

int main(void)
{
    short rez = Getrez();
    void *phys0 = Physbase();
    screen_t *a, *b;
    int i, same = 1;

    t_open();
    for (i = 0; i < 16; i++) pal_before[i] = (short)Setcolor(i, -1);

    t_check(screen_init() == 0);
    a = screen_back();
    t_check(((unsigned long)a->base & 255) == 0);
    t_check(a->line_bytes == (rez == REZ_HIGH ? 80 : 160));
    t_check((long)a->line_bytes * a->height == SCREEN_BYTES);
    t_check((long)a->width * a->planes == 1280 || rez == REZ_HIGH);
    if (rez == REZ_LOW) t_check(a->width == 320 && a->height == 200 && a->planes == 4);
    if (rez == REZ_MED) t_check(a->width == 640 && a->height == 200 && a->planes == 2 && a->aspect_y == 2);
    if (rez == REZ_HIGH) t_check(a->width == 640 && a->height == 400 && a->planes == 1);
    t_check(screen_pen(C_BG) == 0 && screen_pen(C_COAST) != 0);

    screen_flip();
    t_check(Physbase() == a->base);
    b = screen_back();
    t_check(b != a && b->base != a->base);
    screen_flip();
    t_check(Physbase() == b->base);
    t_check(screen_back() == a);

    screen_exit();
    t_check(Physbase() == phys0);
    for (i = 0; i < 16; i++)
        if ((short)Setcolor(i, -1) != pal_before[i]) same = 0;
    t_check(same);
    return t_done();
}
