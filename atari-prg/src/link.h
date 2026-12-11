/* Is an ESP32 there? CMD_HELLO at start, retried a few times a second
 * apart; without an answer the program runs offline and keeps asking
 * every few seconds, so an ESP32 plugged in later is picked up. Pure
 * logic with the clock passed in (host-tested). */
#ifndef LINK_H
#define LINK_H

#define LINK_TRIES 3
#define LINK_RETRY 200L          /* ticks between the first tries: 1 s */
#define LINK_BACKGROUND 2000L    /* ticks between tries when offline: 10 s */

enum { LK_PROBING, LK_OFFLINE, LK_UP };

typedef struct {
    short state;
    short tries;             /* hellos sent since the last answer */
    unsigned long next;      /* when to send the next hello */
    unsigned long hellos;    /* total sent, for tests */
} link_t;

void link_init(link_t *l, unsigned long now);
/* Returns 1 when a CMD_HELLO should be sent now. */
int link_poll(link_t *l, unsigned long now);
/* The ESP32 answered: call on CONFIG, its reply to CMD_HELLO. */
void link_heard(link_t *l);

#endif
