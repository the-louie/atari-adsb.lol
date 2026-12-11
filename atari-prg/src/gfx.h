/* Drawing into a planar framebuffer (see screen.h for the layout). Colours
 * are palette indices (screen_pen()). Coordinates are pixels; lines and
 * spans are checked against the screen and skipped/trimmed if outside, but
 * callers should clip first (clip.h) to avoid the per-call test. */
#ifndef GFX_H
#define GFX_H

#include "screen.h"

void gfx_clear(screen_t *s, short color);
void gfx_pixel(screen_t *s, short x, short y, short color);
void gfx_hline(screen_t *s, short x0, short x1, short y, short color);
/* Bresenham from (x0,y0) to (x1,y1) inclusive: err = dx - dy, step x when
 * 2*err > -dy, step y when 2*err < dx. tools/raster.py mirrors it. */
void gfx_line(screen_t *s, short x0, short y0, short x1, short y1, short color);
/* Span x0..x1 (inclusive) on row y in two colours: pixels whose bit is set
 * in `pat` (bit 15 = the leftmost pixel of each 16) get c2, the rest c1.
 * pat 0 is a plain c1 span. Trimmed to the screen. */
void gfx_span(screen_t *s, short x0, short x1, short y, short c1, short c2, unsigned short pat);
/* A filled rectangle, corners inclusive, trimmed to the screen. */
void gfx_box(screen_t *s, short x0, short y0, short x1, short y1, short color);
/* The same pixels as gfx_line, but only sets the colour's bits and never clears: the
 * result is exact on a background of colour 0 and it touches only the
 * planes the colour uses (one of four for the coastline in ST Low). */
void gfx_line_or(screen_t *s, short x0, short y0, short x1, short y1, short color);

/* Copies a whole 32000-byte framebuffer with movem.l. */
void gfx_copy(unsigned char *dst, const unsigned char *src);

#endif
