/* The mouse through the Line-A variables that the VDI's own mouse handler
 * keeps up to date (its pointer stays hidden, screen.c), and our own arrow
 * drawn on the shown screen with what was under it saved, so moving it
 * never touches the frame being drawn in the back buffer. */
#ifndef MOUSE_H
#define MOUSE_H

#include "screen.h"

#define MOUSE_LEFT 1
#define MOUSE_RIGHT 2

typedef struct {
    short x, y;        /* pixels, clamped to the screen by the VDI */
    short buttons;     /* MOUSE_LEFT | MOUSE_RIGHT while held */
} mouse_t;

/* Presses as the IKBD reports them: mouse_init hooks its mouse vector
 * (mouse_exit puts the old one back), and each press is queued with the
 * pointer's position and the 200 Hz clock, so a click during a long
 * redraw is neither lost nor late. */
typedef struct {
    short buttons;     /* the buttons that went down */
    short x, y;
    unsigned long t;   /* _hz_200 */
} press_t;

void mouse_init(void);
void mouse_exit(void);
int mouse_press(press_t *e);   /* the oldest queued press; 0 when none */
void mouse_push(short buttons, short x, short y, unsigned long t);   /* tests script presses */
void mouse_read(mouse_t *m);
void mouse_set(short x, short y);   /* moves the position (not the arrow) */

/* The arrow with its tip at (x, y) on s: restores under the previous one
 * first. cursor_remove puts back what was under it; cursor_forget drops
 * it without restoring (s was redrawn or is no longer shown). */
void cursor_draw(screen_t *s, short x, short y);
void cursor_remove(void);
void cursor_forget(void);

#define CURSOR_H 16
extern const unsigned short cursor_mask[CURSOR_H], cursor_ink[CURSOR_H];

#endif
