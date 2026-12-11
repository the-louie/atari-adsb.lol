/* The display: resolution detection, two framebuffers for flicker-free
 * redraws, and a palette that is restored on exit.
 *
 *   ST Low     320x200, 4 bitplanes (16 colours)
 *   ST Medium  640x200, 2 bitplanes (4 colours), pixels twice as tall as wide
 *   ST High    640x400, 1 bitplane  (mono)
 *
 * Planes are interleaved per 16 pixels: each group of 16 pixels is `planes`
 * consecutive words, one per bitplane, most significant bit leftmost. */
#ifndef SCREEN_H
#define SCREEN_H

#define REZ_LOW 0
#define REZ_MED 1
#define REZ_HIGH 2
#define SCREEN_BYTES 32000

/* Logical colours; screen_init maps them to what each resolution has. */
/* Logical colours. C_COAST is the shore band and borders; C_LAND/C_LAND2
 * the land and its speckle; C_BOX the label box. */
enum {
    C_BG, C_COAST, C_LAKE, C_AIRCRAFT, C_LABEL, C_ALERT, C_GROUND, C_STATUS,
    C_LAND, C_LAND2, C_BOX, C_ROUTE, C_COUNT
};

typedef struct {
    unsigned char *base;   /* framebuffer, 256-byte aligned */
    short rez;
    short width, height;
    short planes;
    short plane_shift;     /* log2(planes): 2, 1, 0 */
    short line_bytes;      /* 160 in Low and Medium, 80 in High */
    short aspect_x, aspect_y;  /* pixel width:height; Medium is 1:2 */
} screen_t;

int screen_init(void);             /* 0 ok, -1 unsupported resolution or no memory */
void screen_exit(void);            /* restores screen, palette, cursor */
screen_t *screen_back(void);       /* buffer to draw the next frame into */
screen_t *screen_front(void);      /* the buffer shown */
void screen_flip(void);            /* shows the back buffer at the next VBL */
short screen_pen(int logical);     /* colour index for a logical colour */
/* ST Low only: with no shore band on the map (zoomed in), its palette
 * slot shows the route's blue and C_ROUTE uses it; else the shore colour
 * and C_ROUTE the borrowed label slot */
void screen_route_slot(int shores_off);

#endif
