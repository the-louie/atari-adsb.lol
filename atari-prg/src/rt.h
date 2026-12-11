/* Freestanding runtime: the C library subset this program has. */
#ifndef RT_H
#define RT_H

#include <stddef.h>

void *memcpy(void *dst, const void *src, size_t n);
void *memmove(void *dst, const void *src, size_t n);
void *memset(void *dst, int c, size_t n);
int memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);

/* Decimal digits of v into buf, left-padded with zeros to at least `width`
 * digits; returns the length. No sign. */
int fmt_uint(char *buf, unsigned long v, int width);

/* 16x16 -> 32 multiplies in one instruction. gcc would use muls.w/mulu.w
 * for (long)short * short itself, but -fno-expensive-optimizations (see
 * the Makefile) makes it call __mulsi3 instead, ~10x slower. */
#ifdef HOST_TEST
static inline long muls16(short a, short b) { return (long)a * b; }
static inline unsigned long mulu16(unsigned short a, unsigned short b) { return (unsigned long)a * b; }
#else
static inline long muls16(short a, short b)
{
    long r = a;
    __asm__("muls.w %1,%0" : "+d"(r) : "dm"(b) : "cc");
    return r;
}
static inline unsigned long mulu16(unsigned short a, unsigned short b)
{
    unsigned long r = a;
    __asm__("mulu.w %1,%0" : "+d"(r) : "dm"(b) : "cc");
    return r;
}
#endif

#endif
