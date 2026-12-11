/* The few C library functions gcc may emit calls to on its own (struct
 * copies, large zero-fills, comparisons), plus strlen. There is no libc.
 *
 * Also the signed and modulo 32-bit division helpers: libgcc's versions call
 * __udivsi3 with bsr.l, a 68020 instruction (see the Makefile). They are
 * built on libgcc's own __udivsi3 and __mulsi3, which are 68000-safe. Plain
 * '/' or '%' in here would recurse, so they call the helpers by name.
 *
 * gcc must not turn these loops back into calls to themselves, hence
 * no-tree-loop-distribute-patterns. */
#include "rt.h"

/* Host tests use the host libc for these and link only fmt_uint. */
#ifndef HOST_TEST
#define RT_FN __attribute__((optimize("no-tree-loop-distribute-patterns")))

RT_FN void *memcpy(void *dst, const void *src, size_t n)
{
    char *d = dst;
    const char *s = src;
    /* Longs when both are even (the 68000 takes a long at any even
     * address): traffic frames go through here several times */
    if (n >= 8 && !(((unsigned long)d | (unsigned long)s) & 1)) {
        unsigned long *ld = (unsigned long *)d;
        const unsigned long *ls = (const unsigned long *)s;
        size_t k = n >> 2;
        while (k--) *ld++ = *ls++;
        d = (char *)ld;
        s = (const char *)ls;
        n &= 3;
    }
    while (n--) *d++ = *s++;
    return dst;
}

RT_FN void *memmove(void *dst, const void *src, size_t n)
{
    char *d = dst;
    const char *s = src;
    if (d < s) {
        while (n--) *d++ = *s++;
    } else {
        d += n;
        s += n;
        while (n--) *--d = *--s;
    }
    return dst;
}

RT_FN void *memset(void *dst, int c, size_t n)
{
    char *d = dst;
    unsigned long v = (unsigned char)c;
    /* Whole longs once aligned: clearing the 170 KB traffic table a byte
     * at a time took about half a second at 8 MHz. */
    if (n >= 16) {
        if ((unsigned long)d & 1) {
            *d++ = (char)c;
            n--;
        }
        v |= v << 8;
        v |= v << 16;
        {
            unsigned long *l = (unsigned long *)d;
            size_t k = n >> 2;
            while (k--) *l++ = v;
            d = (char *)l;
            n &= 3;
        }
    }
    while (n--) *d++ = (char)c;
    return dst;
}

RT_FN int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *p = a, *q = b;
    for (; n--; p++, q++)
        if (*p != *q) return *p - *q;
    return 0;
}

RT_FN size_t strlen(const char *s)
{
    const char *p = s;
    while (*p) p++;
    return (size_t)(p - s);
}

#endif

int fmt_uint(char *buf, unsigned long v, int width)
{
    char tmp[10];
    int n = 0, i;
    do {
        unsigned long q = v / 10;
        tmp[n++] = (char)('0' + (v - q * 10));
        v = q;
    } while (v);
    while (n < width && n < 10) tmp[n++] = '0';
    for (i = 0; i < n; i++) buf[i] = tmp[n - 1 - i];
    buf[n] = 0;
    return n;
}

#ifndef HOST_TEST
unsigned long __udivsi3(unsigned long a, unsigned long b);
unsigned long __mulsi3(unsigned long a, unsigned long b);
unsigned long __umodsi3(unsigned long a, unsigned long b);
long __divsi3(long a, long b);
long __modsi3(long a, long b);

unsigned long __umodsi3(unsigned long a, unsigned long b)
{
    return a - __mulsi3(__udivsi3(a, b), b);
}

static unsigned long uabs(long v) { return v < 0 ? -(unsigned long)v : (unsigned long)v; }

long __divsi3(long a, long b)
{
    unsigned long q = __udivsi3(uabs(a), uabs(b));
    return (a < 0) != (b < 0) ? -(long)q : (long)q;
}

long __modsi3(long a, long b)
{
    unsigned long r = __umodsi3(uabs(a), uabs(b));
    return a < 0 ? -(long)r : (long)r;
}
#endif
