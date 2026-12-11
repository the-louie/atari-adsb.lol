/* The status line along the bottom of the screen:
 *   <last STATUS text from the ESP32>      Z3/6  23 AC  4s  |
 * Online, the last character is a spinner (| / - \) turning a step per
 * traffic update; other link states are words (NO ESP32, ...). */
#ifndef STATUS_H
#define STATUS_H

#include "screen.h"

enum { LINK_NONE, LINK_NOWIFI, LINK_CONNECTING, LINK_ONLINE, LINK_FEEDERR, LINK_DEMO };

typedef struct {
    char msg[65];
    char place[41];        /* map name, shown when there is no message */
    short link;            /* LINK_* */
    short aircraft;        /* in view or known; the caller decides */
    long age_s;            /* seconds since the data was fetched; <0 = none yet */
    char zoom[8];          /* "3/6": zoom level of the view, "" none */
    unsigned short spin;   /* online: updates received; the spinner's step */
} status_t;

/* Pixel height of the bar (one text line plus a rule above it). */
short status_height(void);
/* Draws the bar over the bottom status_height() rows. */
void status_draw(screen_t *s, const status_t *st);
/* The right-hand part, e.g. "Z3/6  23 AC  4s  ONLINE"; buf needs 40 bytes. */
void status_right(const status_t *st, char *buf);

#endif
