/* Runtime helpers on a real 68000 core: libgcc's 32-bit multiply, divide
 * and modulo, 64-bit shifts, and rt.c's memory functions. Operands are
 * volatile so gcc cannot fold the arithmetic at compile time. */
#include "rt.h"
#include "testlib.h"

static volatile long a = -123456789, b = 1000, big = 0x7fffffff, neg = -7;
static volatile unsigned long ua = 4000000000UL, ub = 70000;
static volatile long long w = 0x0123456789abcdefLL;
static volatile int sh = 20;

struct blob { char c[37]; };
static struct blob s1, s2;

int main(void)
{
    char buf[16];
    int i;

    t_open();
    t_check(a * b == 1097262584);            /* -123456789000 wrapped to 32 bits */
    t_check((unsigned long)big * 2 == 0xfffffffeUL);
    t_check((long)(ub * ub) == (long)4900000000ULL);
    t_check(a / b == -123456);
    t_check(a % b == -789);
    t_check(big / neg == -306783378);
    t_check(big % neg == 1);
    t_check(ua / ub == 57142);
    t_check(ua % ub == 60000);
    t_check(ua / 3 == 1333333333);
    t_check((w << sh) == (long long)0x56789abcdef00000ULL);
    t_check((w >> sh) == 0x123456789aLL);
    t_check(((unsigned long long)-w >> sh) == 0xfedcba98765ULL);

    for (i = 0; i < 37; i++) s1.c[i] = (char)i;
    s2 = s1;                                  /* gcc emits memcpy */
    t_check(memcmp(&s1, &s2, sizeof s1) == 0);
    s2.c[36] = 99;
    t_check(memcmp(&s1, &s2, sizeof s1) < 0);

    memcpy(buf, "abcdefgh", 9);
    memmove(buf + 2, buf, 6);                 /* overlapping, forward */
    t_check(memcmp(buf, "ababcdef", 8) == 0);
    memmove(buf, buf + 2, 6);                 /* overlapping, backward */
    t_check(memcmp(buf, "abcdefef", 8) == 0);
    memset(buf, 'x', 3);
    t_check(memcmp(buf, "xxxdefef", 8) == 0);
    t_check(strlen("hello") == 5 && strlen("") == 0);

    return t_done();
}
