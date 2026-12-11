#include "screen.h"

#include "rt.h"
#include "tos.h"

/* 256-byte alignment: the ST shifter only takes screen addresses in
 * 256-byte steps. Static, so no Malloc can fail at run time. */
static unsigned char fb[2 * SCREEN_BYTES + 256];
static screen_t scr[2];
static int back;
static void *old_phys, *old_log;
static short old_pal[16];
static short pen[C_COUNT];
static int active;

/* ST colour words are 0x0RGB, 3 bits per gun on the ST (the STE adds a
 * fourth, low-order bit per gun above bit 3: see ste_low). */
/* The Empire look (user choice, 2026-09-26): blue sea, green speckled
 * land, a light shore band, white text. In ST Low, slot 3 (shores,
 * borders) has every bit of the fill colours 0-2, so it can be ORed over
 * any of them; plane 3 is the label plane (text.h TEXT_OR): every colour
 * with it set shows white. */
static const short pal_low[16] = {
    0x026, /* 0 sea and lakes */
    0x262, /* 1 land */
    0x151, /* 2 land speckle */
    0x577, /* 3 shore band, borders */
    0x707, /* 4 aircraft: magenta, apart from the red airports (user, 2026-09-26) */
    0x720, /* 5 alert */
    0x555, /* 6 older trail, aircraft on the ground */
    0x001, /* 7 label box */
    0x777, 0x777, 0x777, 0x777, 0x777,
    0x37f,   /* 13: the route ahead (blue), drawn as 8 + 4 + 1: label text ORs to
              * it only over the alert red (planes 0 and 2), which it avoids */
    0x777, 0x777,                                               /* 8-15 labels, markers */
};
/* ST Medium: sea, land, magenta (aircraft), white */
static const short pal_med[4] = {0x026, 0x262, 0x707, 0x777};

/* STE (and later): 4 bits a gun, 0-15, the lowest bit stored above the
 * other three. Finer sea, land, speckle and shore shades; the rest as on
 * the ST. */
#define STE(r, g, b) ((short)(STE_GUN(r) << 8 | STE_GUN(g) << 4 | STE_GUN(b)))
#define STE_GUN(v)   (((v) >> 1) | ((v) & 1) << 3)
static const short ste_low[4] = {STE(0, 5, 13), STE(5, 11, 4), STE(3, 9, 2), STE(11, 15, 15)};
static const short ste_med[2] = {STE(0, 5, 13), STE(5, 11, 4)};
static int ste;

/* _MCH cookie: high word 1 (STE, Mega STE) or more (TT, Falcon) has the
 * 4096-colour palette. No cookie jar (TOS before 1.6): a plain ST. */
static long read_mch(void)
{
    long *jar = *(long **)0x5a0;
    if (!jar) return 0;
    for (; jar[0]; jar += 2)
        if (jar[0] == 0x5f4d4348L) return jar[1];   /* "_MCH" */
    return 0;
}

static short low_colour(int i) { return ste && i < 4 ? ste_low[i] : pal_low[i]; }

/* Colour index per logical colour, per resolution:
 *              BG COAST LAKE AIRCRAFT LABEL ALERT GROUND STATUS LAND LAND2 BOX ROUTE */
static const short pens_low[C_COUNT] = {0, 3, 0, 4, 8, 5, 6, 8, 1, 2, 7, 13};
static const short pens_med[C_COUNT] = {0, 3, 0, 2, 3, 2, 3, 3, 1, 1, 0, 3};
static const short pens_high[C_COUNT] = {0, 1, 0, 1, 1, 1, 1, 1, 0, 1, 0, 1};   /* land: dither */

/* Hide the VDI mouse pointer and the VT52 text cursor while we own the
 * screen. Line-A $A00A/$A009 are the TOS 1.x-safe way to do the mouse. */
static void hide_cursors(int hide)
{
    if (hide) {
        __asm__ volatile(".short 0xa00a" : : : "d0", "d1", "d2", "a0", "a1", "a2", "cc", "memory");
        Cconws("\033f");
    } else {
        Cconws("\033e");
        __asm__ volatile(".short 0xa009" : : : "d0", "d1", "d2", "a0", "a1", "a2", "cc", "memory");
    }
}

int screen_init(void)
{
    short rez = Getrez();
    unsigned long a;
    int i;

    if (rez < REZ_LOW || rez > REZ_HIGH) return -1;

    a = ((unsigned long)fb + 255) & ~255UL;
    for (i = 0; i < 2; i++) {
        screen_t *s = &scr[i];
        s->base = (unsigned char *)a + (unsigned long)i * SCREEN_BYTES;
        s->rez = rez;
        s->width = rez == REZ_LOW ? 320 : 640;
        s->height = rez == REZ_HIGH ? 400 : 200;
        s->planes = rez == REZ_LOW ? 4 : rez == REZ_MED ? 2 : 1;
        s->plane_shift = rez == REZ_LOW ? 2 : rez == REZ_MED ? 1 : 0;
        s->line_bytes = s->width * s->planes / 8;   /* 160, 160, 80 */
        s->aspect_x = 1;
        s->aspect_y = rez == REZ_MED ? 2 : 1;
        memset(s->base, 0, SCREEN_BYTES);
    }

    old_phys = Physbase();
    old_log = Logbase();
    for (i = 0; i < 16; i++) old_pal[i] = (short)Setcolor(i, -1);
    ste = (Supexec(read_mch) >> 16) >= 1;

    if (rez == REZ_LOW) {
        for (i = 0; i < 16; i++) Setcolor(i, low_colour(i));
        for (i = 0; i < C_COUNT; i++) pen[i] = pens_low[i];
    } else if (rez == REZ_MED) {
        for (i = 0; i < 4; i++) Setcolor(i, ste && i < 2 ? ste_med[i] : pal_med[i]);
        for (i = 0; i < C_COUNT; i++) pen[i] = pens_med[i];
    } else {
        /* Mono: keep the monitor's normal white background, draw in black */
        for (i = 0; i < C_COUNT; i++) pen[i] = pens_high[i];
    }

    hide_cursors(1);
    back = 1;
    Setscreen(scr[0].base, scr[0].base, -1);
    Vsync();
    active = 1;
    return 0;
}

void screen_exit(void)
{
    int i;
    if (!active) return;
    Setscreen(old_log, old_phys, -1);
    Vsync();
    for (i = 0; i < 16; i++) Setcolor(i, old_pal[i]);
    hide_cursors(0);
    Cconws("\033E");
    active = 0;
}

screen_t *screen_back(void) { return &scr[back]; }

screen_t *screen_front(void) { return &scr[back ^ 1]; }

void screen_flip(void)
{
    Setscreen(scr[back].base, scr[back].base, -1);
    Vsync();
    back ^= 1;
}

short screen_pen(int logical) { return pen[logical]; }

void screen_route_slot(int shores_off)
{
    if (scr[0].rez != REZ_LOW) return;
    Setcolor(3, shores_off ? 0x37f : low_colour(3));
    pen[C_ROUTE] = shores_off ? 3 : pens_low[C_ROUTE];
}
