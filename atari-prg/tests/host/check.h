/* Tiny assertion helper for host unit tests. */
#ifndef CHECK_H
#define CHECK_H
#include <stdio.h>

static int check_fails;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);          \
            check_fails++;                                               \
        }                                                                \
    } while (0)
#define CHECK_DONE()                                                     \
    (printf(check_fails ? "%d FAILED\n" : "all passed\n", check_fails),  \
     check_fails != 0)
#endif
