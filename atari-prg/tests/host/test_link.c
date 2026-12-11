/* link.c: three hellos a second apart, then offline with a hello every
 * 10 s after the last, and any answer ends the probing. */
#include "../../src/link.c"
#include "check.h"

int main(void)
{
    link_t l;
    unsigned long t;
    int sent = 0;

    link_init(&l, 1000);
    CHECK(link_poll(&l, 1000) == 1 && l.state == LK_PROBING);
    CHECK(link_poll(&l, 1100) == 0);
    CHECK(link_poll(&l, 1200) == 1 && l.state == LK_PROBING);
    CHECK(link_poll(&l, 1400) == 1 && l.state == LK_OFFLINE);   /* third, unanswered */
    for (t = 1401; t < 1400 + 2000; t += 10) sent += link_poll(&l, t);
    CHECK(sent == 0);
    CHECK(link_poll(&l, 3400) == 1 && l.hellos == 4 && l.state == LK_OFFLINE);

    link_heard(&l);
    CHECK(l.state == LK_UP && link_poll(&l, 99999) == 0);

    /* Clock wrap: still due by the signed difference */
    link_init(&l, 0xfffffff0UL);
    CHECK(link_poll(&l, 0xfffffff0UL) == 1);
    CHECK(link_poll(&l, 0xfffffff0UL + 100) == 0);
    CHECK(link_poll(&l, 0xfffffff0UL + 200) == 1);
    return CHECK_DONE();
}
