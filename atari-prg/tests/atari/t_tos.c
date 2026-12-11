/* TOS wrappers: each call returns sane values under EmuTOS, and d2/a2
 * survive a function full of traps (the m68k ELF ABI requirement). */
#include "testlib.h"

static long hz200(void) { return *(volatile long *)0x4ba; }

static volatile long rez, iorec, bst, ticks;

static void __attribute__((noinline)) lots_of_traps(void)
{
    Cconws("t_tos: traps\r\n");
    rez = Getrez();
    iorec = (long)Iorec(0);
    bst = Bconstat(DEV_CON);
    ticks = Supexec(hz200);
    Vsync();
}

int main(void)
{
    long d2v, a2v, t0, h, n;
    char buf[8];
    void *p;

    t_open();

    __asm__ volatile("move.l #0x2222d2d2,%%d2\n\tmove.l #0xa2a2a2a2,%%a2\n\t"
                     "jsr (%2)\n\tmove.l %%d2,%0\n\tmove.l %%a2,%1"
                     : "=m"(d2v), "=m"(a2v)
                     : "a"(lots_of_traps)
                     : "d0", "d1", "d2", "a0", "a1", "a2", "cc", "memory");
    t_check(d2v == 0x2222d2d2);
    t_check(a2v == (long)0xa2a2a2a2);

    t_check(rez == 0);              /* harness boots in ST Low */
    t_check(iorec != 0);
    t_check(bst == 0);              /* no key waiting */
    t_check(ticks > 0);

    t0 = Supexec(hz200);
    Vsync();
    Vsync();
    t_check(Supexec(hz200) > t0);   /* 200 Hz timer runs */

    t_check(Physbase() != 0 && Physbase() == Logbase());

    t_check(Malloc(-1) > 32768);
    p = (void *)Malloc(1000);
    t_check(p != 0);
    t_check(Mfree(p) == 0);

    h = Fcreate("C:\\T_TOS.DAT", 0);
    t_check(h > 0);
    t_check(Fwrite(h, 5, "hello") == 5);
    t_check(Fclose(h) == 0);
    h = Fopen("C:\\T_TOS.DAT", FO_READ);
    t_check(h > 0);
    t_check(Fseek(1, h, 0) == 1);
    n = Fread(h, 8, buf);
    t_check(n == 4 && buf[0] == 'e' && buf[3] == 'o');
    Fclose(h);
    t_check(Fdelete("C:\\T_TOS.DAT") == 0);
    t_check(Fopen("C:\\T_TOS.DAT", FO_READ) < 0);

    return t_done();
}
