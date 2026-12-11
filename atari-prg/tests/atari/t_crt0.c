/* crt0: BSS is zeroed, initialised data is intact, the stack sits in the
 * block kept by Mshrink, and main runs. Uses its own inline GEMDOS calls
 * because it is tested before tos.S exists. */

extern char *_BasePage;

/* volatile, or gcc proves both checks at compile time and drops them */
static volatile long data_word = 0x12345678;
static volatile long bss_words[512];

static long gemdos_create(const char *name)
{
    register long r __asm__("d0");
    __asm__ volatile("clr.w -(%%sp)\n\tmove.l %1,-(%%sp)\n\tmove.w #0x3c,-(%%sp)\n\t"
                     "trap #1\n\taddq.l #8,%%sp"
                     : "=r"(r) : "a"(name) : "d1", "d2", "a1", "a2", "cc", "memory");
    return r;
}

static void gemdos_write(short h, const char *buf, long n)
{
    __asm__ volatile("move.l %2,-(%%sp)\n\tmove.l %1,-(%%sp)\n\tmove.w %0,-(%%sp)\n\t"
                     "move.w #0x40,-(%%sp)\n\ttrap #1\n\tlea 12(%%sp),%%sp"
                     : : "d"(h), "d"(n), "a"(buf) : "d0", "d1", "d2", "a0", "a1", "a2", "cc",
                       "memory");
}

static void gemdos_close(short h)
{
    __asm__ volatile("move.w %0,-(%%sp)\n\tmove.w #0x3e,-(%%sp)\n\ttrap #1\n\taddq.l #4,%%sp"
                     : : "d"(h) : "d0", "d1", "d2", "a0", "a1", "a2", "cc", "memory");
}

static short out;

static void say(const char *s)
{
    long n = 0;
    while (s[n]) n++;
    gemdos_write(out, s, n);
}

int main(void)
{
    int ok = 1;
    char *sp;
    unsigned long bss_end, keep;
    int i;

    out = (short)gemdos_create("C:\\RESULT.TXT");

    for (i = 0; i < 512; i++)
        if (bss_words[i]) ok = 0;
    say(ok ? "bss zero: ok\r\n" : "bss zero: FAIL\r\n");

    if (data_word != 0x12345678) {
        say("data: FAIL\r\n");
        ok = 0;
    } else {
        say("data: ok\r\n");
    }

    __asm__ volatile("move.l %%sp,%0" : "=r"(sp));
    bss_end = *(unsigned long *)(_BasePage + 0x18) + *(unsigned long *)(_BasePage + 0x1c);
    keep = (unsigned long)_BasePage + 0x100 + *(unsigned long *)(_BasePage + 0x0c) +
           *(unsigned long *)(_BasePage + 0x14) + *(unsigned long *)(_BasePage + 0x1c) + 32768;
    if ((unsigned long)sp > bss_end && (unsigned long)sp <= keep) {
        say("stack: ok\r\n");
    } else {
        say("stack: FAIL\r\n");
        ok = 0;
    }

    say(ok ? "PASS\r\n" : "FAIL\r\n");
    gemdos_close(out);
    return 0;
}
