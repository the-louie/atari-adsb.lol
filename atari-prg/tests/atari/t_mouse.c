/* mouse.c: the position through Line-A, the arrow drawn and taken away
 * again exactly (at the screen's bottom right corner too), and the
 * presses as Hatari makes them (t_mouse.setup: right down, right up,
 * a left double click), latched by the mouse interrupt. t_mouse.check compares the arrow with sceneref. */
#include "dump.h"
#include "gfx.h"
#include "mouse.h"
#include "rt.h"
#include "testlib.h"

static unsigned char bg[32000];

static long hz200(void) { return *(volatile long *)0x4ba; }

/* Waits for the next queued press, never looking at the buttons
 * themselves: the interrupt must have latched it; 0 on timeout */
static int wait_press(press_t *e)
{
    long end = Supexec(hz200) + 200L * 600;   /* emulated time runs ahead of the injector */
    while (Supexec(hz200) < end)
        if (mouse_press(e)) return 1;
    return 0;
}

int main(void)
{
    screen_t *s;
    mouse_t m;
    press_t e;
    unsigned long t;
    short x, maxc;
    long fh;

    t_open();
    t_check(screen_init() == 0);
    s = screen_front();
    maxc = (short)((1 << s->planes) - 1);
    for (x = 0; x < s->width; x += 20)
        gfx_box(s, x, 0, x + 19, s->height - 1, (short)((x / 20) % (maxc + 1)));
    memcpy(bg, s->base, 32000);

    mouse_init();
    mouse_set(100, 50);
    mouse_read(&m);
    t_check(m.x == 100 && m.y == 50);

    cursor_draw(s, 100, 50);
    t_check(memcmp(bg, s->base, 32000) != 0);
    cursor_draw(s, s->width - 5, s->height - 7);   /* moves: 100,50 restored */
    t_check(dump_screen("C:\\ARROW.BIN") == 0);
    cursor_remove();
    t_check(memcmp(bg, s->base, 32000) == 0);
    mouse_set(37, 90);
    cursor_draw(s, 37, 90);
    cursor_forget();                               /* stays drawn */
    cursor_remove();
    t_check(memcmp(bg, s->base, 32000) != 0);

    fh = Fcreate("C:\\MOUSE.UP", 0);
    Fclose((short)fh);
    /* right down and up: one right press; the double click: two left
     * presses within the app's 0.3 s */
    t_check(wait_press(&e) && e.buttons == MOUSE_RIGHT && e.x == 37 && e.y == 90);
    t_check(wait_press(&e) && e.buttons == MOUSE_LEFT);
    t = e.t;
    t_check(wait_press(&e) && e.buttons == MOUSE_LEFT && e.t - t <= 60);
    t_check(!mouse_press(&e));

    mouse_exit();
    screen_exit();
    return t_done();
}
