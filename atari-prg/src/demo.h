/* Demo traffic when no ESP32 is attached: 3-7 aircraft, each entering the
 * view from outside on a straight line that crosses it, leaving the far
 * side, then coming back from another edge point at another angle. Pure
 * logic with a seeded generator (host-tested); it produces ordinary
 * AIRCRAFT payloads, so the display treats it like the real feed. */
#ifndef DEMO_H
#define DEMO_H

#include "clip.h"

#define DEMO_MIN 3
#define DEMO_MAX 7

typedef struct {
    long fx, fy;           /* position, decametres * 256 */
    long vx, vy;           /* per second, same units */
    short entered;         /* has been inside the view */
    short age;             /* seconds since spawn */
    short life;            /* seconds a crossing takes (for a stuck check) */
    unsigned char track, gs, n;
    short alt;             /* 25 ft units */
} demo_ac;

typedef struct {
    unsigned long seed;
    short count;
    short respawns;        /* total, for tests */
    cliprect view;
    demo_ac ac[DEMO_MAX];
} demo_t;

void demo_init(demo_t *d, const cliprect *view, unsigned long seed);
void demo_step(demo_t *d);   /* one second */
/* Writes an AIRCRAFT payload into buf (3 + 7*25 bytes); returns its length. */
unsigned short demo_payload(const demo_t *d, unsigned char *buf);
/* Heading of a vector, 360/256 units clockwise from north (+y). */
unsigned char demo_track(long dx, long dy);

#endif
