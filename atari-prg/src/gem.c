#include "gem.h"

#include "rt.h"
#include "tos.h"

/* AES parameter block (the GEM calling convention: trap #2, d0 = 200) */
static short control[5], global[15], int_in[16], int_out[7];
static const void *addr_in[3];
static void *addr_out[1];
static void *aespb[6] = {control, global, int_in, int_out, addr_in, addr_out};

static short aes(short op, short nin, short nout, short nain)
{
    control[0] = op;
    control[1] = nin;
    control[2] = nout;
    control[3] = nain;
    control[4] = 0;
    __asm__ volatile("move.l %0,%%d1\n\tmove.w #200,%%d0\n\ttrap #2"
                     : : "r"((void *)aespb) : "d0", "d1", "d2", "a0", "a1", "a2", "cc", "memory");
    return int_out[0];
}

#define ARROW 0
#define M_ON 257

int gem_pick(const char *pattern, const char *preset, const char *title, char *out)
{
    static char path[128], file[16];
    short drv, id, ok, n;
    char *p;

    global[0] = 0;
    id = aes(10, 0, 1, 0);                 /* appl_init */
    if (id < 0 || global[0] == 0) return -1;

    /* "C:\FOLDER\*.MAP" from the current drive and folder */
    drv = (short)TOS_W(1, 0x19);           /* Dgetdrv */
    path[0] = (char)('A' + drv);
    path[1] = ':';
    TOS_WLW(1, 0x47, path + 2, 0);         /* Dgetpath of the current drive */
    n = (short)strlen(path);
    if (n == 2 || path[n - 1] != '\\') path[n++] = '\\';
    memcpy(path + n, pattern, strlen(pattern) + 1);
    memcpy(file, preset, strlen(preset) + 1);

    int_in[0] = ARROW;
    aes(78, 1, 1, 1);                      /* graf_mouse: arrow */
    int_in[0] = M_ON;
    aes(78, 1, 1, 1);                      /*   and show it */

    addr_in[0] = path;
    addr_in[1] = file;
    addr_in[2] = title;
    if (global[0] >= 0x0140) aes(91, 0, 2, 3);   /* fsel_exinput, TOS 1.4+ */
    else aes(90, 0, 2, 2);                       /* fsel_input */
    ok = int_out[1];
    aes(19, 0, 1, 0);                      /* appl_exit */
    if (!ok || !file[0]) return 0;

    /* Folder part of the (possibly changed) path, then the chosen file */
    p = path + strlen(path);
    while (p > path && p[-1] != '\\' && p[-1] != ':') p--;
    n = (short)(p - path);
    memcpy(out, path, n);
    memcpy(out + n, file, strlen(file) + 1);
    return 1;
}
