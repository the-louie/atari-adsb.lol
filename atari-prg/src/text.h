/* Text in the TOS system font, found through Line-A ($A000), so no font
 * data ships with the program: 8x8 in ST Low and Medium, 8x16 in High,
 * as the desktop uses. The small font (labels) is 6x6 in Low and Medium,
 * 8x8 in High. */
#ifndef TEXT_H
#define TEXT_H

#include "screen.h"

#define TEXT_TRANSPARENT (-1)
/* bg value: OR the ink into the planes of fg only, touching nothing else.
 * Much faster; exact when fg's planes win over everything beneath (a
 * colour whose planes are all set, or ST Low's label plane). */
#define TEXT_OR (-2)

int text_init(const screen_t *s);   /* 0 ok */
void text_small(int on);            /* switch to the small font and back */
short text_height(void);            /* 6, 8 or 16 */
short text_cell(void);              /* 6 or 8: the character advance */
#define TEXT_WIDTH 8                /* the normal font's advance */
short text_width(const char *str);
/* Draws str with its top-left at (x, y). bg is a colour index, or
 * TEXT_TRANSPARENT to leave background pixels alone. Glyphs are clipped to
 * the screen. */
void text_draw(screen_t *s, short x, short y, const char *str, short fg, short bg);

/* The glyph bitmap in use: height bytes per character, rows at `stride`,
 * each glyph row left-aligned in its byte. */
const unsigned char *text_font(short *first, short *last, short *stride);

#endif
