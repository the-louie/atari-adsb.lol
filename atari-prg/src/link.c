#include "link.h"

void link_init(link_t *l, unsigned long now)
{
    l->state = LK_PROBING;
    l->tries = 0;
    l->next = now;
    l->hellos = 0;
}

int link_poll(link_t *l, unsigned long now)
{
    if (l->state == LK_UP || (long)(now - l->next) < 0) return 0;
    l->tries++;
    l->hellos++;
    /* The last probe goes out, then we are offline until an answer */
    if (l->state == LK_PROBING && l->tries >= LINK_TRIES) l->state = LK_OFFLINE;
    l->next = now + (l->state == LK_OFFLINE ? LINK_BACKGROUND : LINK_RETRY);
    return 1;
}

void link_heard(link_t *l)
{
    l->state = LK_UP;
    l->tries = 0;
}
