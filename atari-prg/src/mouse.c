#include "mouse.h"

#include "gfx.h"
#include "rt.h"
#include "tos.h"

/* Line-A variables, as offsets from the base $A000 returns in a0 */
#define GCURX (-602)
#define GCURY (-600)
#define MOUSE_BT (-596)

static volatile short *la;

/* mousevec.S: calls the old handler, then mouse_packet */
void mouse_hook(void);
void (*mouse_old)(void);
void mouse_packet(const unsigned char *p);
static void (**mousevec)(void);

#define QUEUE 8
static volatile press_t queue[QUEUE];
static volatile short q_in, q_out;
static short last_bt;

void mouse_init(void)
{
    register volatile short *a0 __asm__("a0");
    __asm__ volatile(".short 0xa000" : "=r"(a0) : : "d0", "d1", "d2", "a1", "a2", "cc", "memory");
    la = a0;
    if (mousevec) return;
    q_in = q_out = 0;
    last_bt = la[MOUSE_BT / 2] & (MOUSE_LEFT | MOUSE_RIGHT);
    mousevec = (void (**)(void))((char *)Kbdvbase() + 16);   /* KBDVECS.mousevec */
    mouse_old = *mousevec;
    *mousevec = mouse_hook;   /* one long write: no interrupt sees half of it */
}

void mouse_exit(void)
{
    if (!mousevec) return;
    *mousevec = mouse_old;
    mousevec = 0;
}

void mouse_push(short buttons, short x, short y, unsigned long t)
{
    short next = (short)((q_in + 1) & (QUEUE - 1));
    if (next == q_out) return;   /* full: 8 presses unread */
    queue[q_in].buttons = buttons;
    queue[q_in].x = x;
    queue[q_in].y = y;
    queue[q_in].t = t;
    q_in = next;
}

/* Interrupt time, supervisor mode: a relative mouse packet starts
 * 0xf8-0xfb, bit 1 the left button, bit 0 the right */
void mouse_packet(const unsigned char *p)
{
    short b, down;
    if ((p[0] & 0xfc) != 0xf8) return;
    b = (short)((p[0] & 2 ? MOUSE_LEFT : 0) | (p[0] & 1 ? MOUSE_RIGHT : 0));
    down = b & ~last_bt;
    last_bt = b;
    if (down) mouse_push(down, la[GCURX / 2], la[GCURY / 2], *(volatile unsigned long *)0x4ba);
}

int mouse_press(press_t *e)
{
    if (q_in == q_out) return 0;
    e->buttons = queue[q_out].buttons;
    e->x = queue[q_out].x;
    e->y = queue[q_out].y;
    e->t = queue[q_out].t;
    q_out = (short)((q_out + 1) & (QUEUE - 1));
    return 1;
}

void mouse_read(mouse_t *m)
{
    m->x = la[GCURX / 2];
    m->y = la[GCURY / 2];
    m->buttons = la[MOUSE_BT / 2] & (MOUSE_LEFT | MOUSE_RIGHT);
}

void mouse_set(short x, short y)
{
    la[GCURX / 2] = x;
    la[GCURY / 2] = y;
}

/* The GEM arrow: mask pixels in the outline colour, ink over them in the
 * fill colour; bit 15 is the leftmost pixel, the tip at the top left. */
const unsigned short cursor_mask[CURSOR_H] = {
    0xC000, 0xE000, 0xF000, 0xF800, 0xFC00, 0xFE00, 0xFF00, 0xFF80,
    0xFFC0, 0xFE00, 0xEF00, 0xCF00, 0x8780, 0x0780, 0x0380, 0x0000,
};
const unsigned short cursor_ink[CURSOR_H] = {
    0x0000, 0x4000, 0x6000, 0x7000, 0x7800, 0x7C00, 0x7E00, 0x7F00,
    0x7C00, 0x6C00, 0x4600, 0x0600, 0x0300, 0x0300, 0x0000, 0x0000,
};

/* Under the arrow: two 16-pixel groups (it rarely sits on a boundary) of
 * every plane, per row */
static screen_t *on;
static unsigned short *saved_at[CURSOR_H];
static unsigned short saved[CURSOR_H][8];
static short saved_rows, saved_words;

void cursor_remove(void)
{
    short r, k;
    for (r = 0; r < saved_rows; r++)
        for (k = 0; k < saved_words; k++) saved_at[r][k] = saved[r][k];
    on = 0;
    saved_rows = 0;
}

void cursor_forget(void)
{
    on = 0;
    saved_rows = 0;
}

void cursor_draw(screen_t *s, short x, short y)
{
    short r, c, g, fill, edge;
    if (on) cursor_remove();
    if (x < 0 || y < 0 || x >= s->width || y >= s->height) return;
    g = x >> 4;
    saved_words = (g + 1 < s->width >> 4 ? 2 : 1) * s->planes;
    saved_rows = y + CURSOR_H <= s->height ? CURSOR_H : s->height - y;
    for (r = 0; r < saved_rows; r++) {
        unsigned short *w = (unsigned short *)(s->base + mulu16((unsigned short)(y + r),
                                               (unsigned short)s->line_bytes)) + (g << s->plane_shift);
        saved_at[r] = w;
        for (c = 0; c < saved_words; c++) saved[r][c] = w[c];
    }
    on = s;
    /* White arrow, dark edge: ST Low's label white over the box colour */
    fill = screen_pen(C_LABEL);
    edge = s->rez == REZ_HIGH ? 1 : screen_pen(C_BOX);
    if (s->rez == REZ_HIGH) fill = 0;
    for (r = 0; r < saved_rows; r++)
        for (c = 0; c < 16 && x + c < s->width; c++) {
            unsigned short bit = (unsigned short)(0x8000u >> c);
            if (cursor_ink[r] & bit) gfx_pixel(s, x + c, y + r, fill);
            else if (cursor_mask[r] & bit) gfx_pixel(s, x + c, y + r, edge);
        }
}
