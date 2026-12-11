/* TOS system calls: GEMDOS (trap #1), BIOS (trap #13), XBIOS (trap #14).
 *
 * Each call is inline asm that pushes word/long arguments right to left,
 * traps and pops. TOS may clobber d0-d2 and a0-a2, but the m68k ELF ABI
 * expects d2 and a2 to survive a call, so every wrapper lists d1, d2, a0,
 * a1 and a2 as clobbered: the compiler then saves whatever it keeps in them
 * (exactly what a movem.l d2/a2 wrapper would do, but only where needed).
 * Arguments use "r" constraints: an sp-relative memory operand would be
 * wrong after the first push.
 *
 * Only TOS 1.x/2.x calls are used, so real hardware behaves like EmuTOS. */
#ifndef TOS_H
#define TOS_H

#define TOS_CLOBBERS "d1", "d2", "a0", "a1", "a2", "cc", "memory"

#define TOS_W(t, f) __extension__({                                          \
    register long _r __asm__("d0");                                          \
    __asm__ volatile("move.w %1,-(%%sp)\n\ttrap #" #t "\n\taddq.l #2,%%sp" \
                     : "=r"(_r) : "i"(f) : TOS_CLOBBERS);                    \
    _r; })

#define TOS_WW(t, f, a) __extension__({                                      \
    register long _r __asm__("d0");                                          \
    short _a = (short)(a);                                                   \
    __asm__ volatile("move.w %2,-(%%sp)\n\tmove.w %1,-(%%sp)\n\t"            \
                     "trap #" #t "\n\taddq.l #4,%%sp"                        \
                     : "=r"(_r) : "i"(f), "r"(_a) : TOS_CLOBBERS);           \
    _r; })

#define TOS_WL(t, f, a) __extension__({                                      \
    register long _r __asm__("d0");                                          \
    long _a = (long)(a);                                                     \
    __asm__ volatile("move.l %2,-(%%sp)\n\tmove.w %1,-(%%sp)\n\t"            \
                     "trap #" #t "\n\taddq.l #6,%%sp"                        \
                     : "=r"(_r) : "i"(f), "r"(_a) : TOS_CLOBBERS);           \
    _r; })

#define TOS_WWW(t, f, a, b) __extension__({                                  \
    register long _r __asm__("d0");                                          \
    short _a = (short)(a), _b = (short)(b);                                  \
    __asm__ volatile("move.w %3,-(%%sp)\n\tmove.w %2,-(%%sp)\n\t"            \
                     "move.w %1,-(%%sp)\n\ttrap #" #t "\n\taddq.l #6,%%sp"   \
                     : "=r"(_r) : "i"(f), "r"(_a), "r"(_b) : TOS_CLOBBERS);  \
    _r; })

#define TOS_WLW(t, f, a, b) __extension__({                                  \
    register long _r __asm__("d0");                                          \
    long _a = (long)(a);                                                     \
    short _b = (short)(b);                                                   \
    __asm__ volatile("move.w %3,-(%%sp)\n\tmove.l %2,-(%%sp)\n\t"            \
                     "move.w %1,-(%%sp)\n\ttrap #" #t "\n\taddq.l #8,%%sp"   \
                     : "=r"(_r) : "i"(f), "r"(_a), "r"(_b) : TOS_CLOBBERS);  \
    _r; })

#define TOS_WWLL(t, f, a, b, c) __extension__({                              \
    register long _r __asm__("d0");                                          \
    short _a = (short)(a);                                                   \
    long _b = (long)(b), _c = (long)(c);                                     \
    __asm__ volatile("move.l %4,-(%%sp)\n\tmove.l %3,-(%%sp)\n\t"            \
                     "move.w %2,-(%%sp)\n\tmove.w %1,-(%%sp)\n\t"            \
                     "trap #" #t "\n\tlea 12(%%sp),%%sp"                     \
                     : "=r"(_r) : "i"(f), "r"(_a), "r"(_b), "r"(_c)          \
                     : TOS_CLOBBERS);                                        \
    _r; })

#define TOS_WLWW(t, f, a, b, c) __extension__({                              \
    register long _r __asm__("d0");                                          \
    long _a = (long)(a);                                                     \
    short _b = (short)(b), _c = (short)(c);                                  \
    __asm__ volatile("move.w %4,-(%%sp)\n\tmove.w %3,-(%%sp)\n\t"            \
                     "move.l %2,-(%%sp)\n\tmove.w %1,-(%%sp)\n\t"            \
                     "trap #" #t "\n\tlea 10(%%sp),%%sp"                     \
                     : "=r"(_r) : "i"(f), "r"(_a), "r"(_b), "r"(_c)          \
                     : TOS_CLOBBERS);                                        \
    _r; })

#define TOS_WLLW(t, f, a, b, c) __extension__({                              \
    register long _r __asm__("d0");                                          \
    long _a = (long)(a), _b = (long)(b);                                     \
    short _c = (short)(c);                                                   \
    __asm__ volatile("move.w %4,-(%%sp)\n\tmove.l %3,-(%%sp)\n\t"            \
                     "move.l %2,-(%%sp)\n\tmove.w %1,-(%%sp)\n\t"            \
                     "trap #" #t "\n\tlea 12(%%sp),%%sp"                     \
                     : "=r"(_r) : "i"(f), "r"(_a), "r"(_b), "r"(_c)          \
                     : TOS_CLOBBERS);                                        \
    _r; })

/* Six word arguments: only Rsconf. Pushed as three longs (high word
 * first on the stack = earlier argument) to stay within the free data
 * registers. */
#define TOS_W6(t, f, a, b, c, d, e, g) __extension__({                        \
    register long _r __asm__("d0");                                           \
    long _ab = ((long)(unsigned short)(a) << 16) | (unsigned short)(b);       \
    long _cd = ((long)(unsigned short)(c) << 16) | (unsigned short)(d);       \
    long _eg = ((long)(unsigned short)(e) << 16) | (unsigned short)(g);       \
    __asm__ volatile("move.l %4,-(%%sp)\n\tmove.l %3,-(%%sp)\n\t"             \
                     "move.l %2,-(%%sp)\n\tmove.w %1,-(%%sp)\n\t"             \
                     "trap #" #t "\n\tlea 14(%%sp),%%sp"                      \
                     : "=r"(_r) : "i"(f), "r"(_ab), "r"(_cd), "r"(_eg)        \
                     : TOS_CLOBBERS);                                         \
    _r; })

/* GEMDOS */
#define Crawio(c)            TOS_WW(1, 0x06, c)
#define Crawcin()            TOS_W(1, 0x07)
#define Cconws(s)            TOS_WL(1, 0x09, s)
#define Cconis()             TOS_W(1, 0x0b)
#define Super(sp)            TOS_WL(1, 0x20, sp)
#define Fcreate(name, attr)  TOS_WLW(1, 0x3c, name, attr)
#define Fopen(name, mode)    TOS_WLW(1, 0x3d, name, mode)
#define Fclose(h)            TOS_WW(1, 0x3e, h)
#define Fread(h, n, buf)     TOS_WWLL(1, 0x3f, h, n, buf)
#define Fwrite(h, n, buf)    TOS_WWLL(1, 0x40, h, n, buf)
#define Fdelete(name)        TOS_WL(1, 0x41, name)
#define Dcreate(path)        TOS_WL(1, 0x39, path)
#define Fseek(off, h, mode)  TOS_WLWW(1, 0x42, off, h, mode)
#define Malloc(n)            TOS_WL(1, 0x48, n)
#define Mfree(p)             TOS_WL(1, 0x49, p)
#define Pterm(code)          TOS_WW(1, 0x4c, code)
#define Fsetdta(dta)         TOS_WL(1, 0x1a, dta)
#define Fsfirst(spec, attr)  TOS_WLW(1, 0x4e, spec, attr)
#define Fsnext()             TOS_W(1, 0x4f)

/* Disk transfer area filled by Fsfirst */
typedef struct {
    char reserved[21];
    unsigned char attrib;
    unsigned short time, date;
    unsigned long length;
    char name[14];
} dta_t;

/* BIOS. Device numbers: 1 = AUX (serial), 2 = CON (screen/keyboard). */
#define DEV_AUX 1
#define DEV_CON 2
#define Bconstat(dev)        TOS_WW(13, 1, dev)
#define Bconin(dev)          TOS_WW(13, 2, dev)
#define Bconout(dev, c)      TOS_WWW(13, 3, dev, c)
#define Kbshift(mode)        TOS_WW(13, 11, mode)

/* XBIOS */
#define Physbase()           ((void *)TOS_W(14, 2))
#define Logbase()            ((void *)TOS_W(14, 3))
#define Getrez()             ((short)TOS_W(14, 4))
#define Setscreen(log, phys, rez) TOS_WLLW(14, 5, log, phys, rez)
#define Setpalette(pal)      TOS_WL(14, 6, pal)
#define Setcolor(n, c)       TOS_WWW(14, 7, n, c)   /* old colour; -1 only reads */
#define Iorec(dev)           ((void *)TOS_WW(14, 14, dev))
#define Rsconf(speed, flow, ucr, rsr, tsr, scr) \
                             TOS_W6(14, 15, speed, flow, ucr, rsr, tsr, scr)
#define Kbdvbase()           ((void *)TOS_W(14, 34))
#define Vsync()              TOS_W(14, 37)
#define Supexec(fn)          TOS_WL(14, 38, fn)
#define Bconmap(dev)         TOS_WW(14, 44, dev)

/* GEMDOS file modes and errors */
#define FO_READ   0
#define FO_WRITE  1
#define FO_RW     2
#define E_OK      0

#endif
