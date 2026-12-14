/* The Help key's overlay: the keys, the mouse, and what the colours mean. */
#ifndef HELP_H
#define HELP_H
#include "screen.h"

#define SC_HELP 0x62   /* the ST's Help key (scan code; no ASCII) */

/* Draws the overlay centred on the screen; returns its height in pixels. */
short help_draw(screen_t *s);
/* Where legend row i's colour sample is drawn (for tests). Rows: aircraft,
 * ground, emergency, route. */
void help_sample_at(const screen_t *s, short i, short *x, short *y);

#endif
