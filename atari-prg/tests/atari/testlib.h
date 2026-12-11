/* Minimal test reporting for Hatari test programs. Each check writes one
 * line to C:\RESULT.TXT; t_done() writes the verdict line that
 * tools/run-atari-test.sh reads ("PASS" or "FAIL"). */
#ifndef TESTLIB_H
#define TESTLIB_H

#include "natfeats.h"
#include "tos.h"

static short t_fh;
static int t_failed;

static void t_puts(const char *s)
{
    long n = 0;
    while (s[n]) n++;
    Fwrite(t_fh, n, s);
}

static void __attribute__((unused)) t_hex(unsigned long v)
{
    char b[11];
    int i;
    b[0] = '0';
    b[1] = 'x';
    for (i = 0; i < 8; i++) b[2 + i] = "0123456789abcdef"[(v >> (28 - 4 * i)) & 15];
    b[10] = 0;
    t_puts(b);
}

static void t_dec(long v)
{
    char b[12];
    int i = 11;
    int neg = v < 0;
    unsigned long u = neg ? -(unsigned long)v : (unsigned long)v;
    b[i] = 0;
    do {
        b[--i] = '0' + u % 10;
        u /= 10;
    } while (u);
    if (neg) b[--i] = '-';
    t_puts(b + i);
}

static void t_open(void) { t_fh = (short)Fcreate("C:\\RESULT.TXT", 0); }

#define t_check(cond) t_check_(!!(cond), #cond, __LINE__)
static void __attribute__((unused)) t_check_(int ok, const char *what, int line)
{
    t_puts(ok ? "ok   " : "FAIL ");
    t_puts(what);
    t_puts("  (line ");
    t_dec(line);
    t_puts(")\r\n");
    if (!ok) t_failed = 1;
}

/* Writes the verdict and ends the emulator (NatFeats), so a test costs
 * only as long as it runs. */
static int t_done(void)
{
    t_puts(t_failed ? "FAIL\r\n" : "PASS\r\n");
    Fclose(t_fh);
    nf_shutdown();
    return t_failed;
}

#endif
