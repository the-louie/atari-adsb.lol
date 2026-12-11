/* Hatari Native Features, for test programs only: NF_SHUTDOWN ends the
 * emulator as soon as a test is done instead of idling until --run-vbls
 * runs out. On real hardware the NatFeats opcodes are illegal
 * instructions, so nothing outside tests may use this. */
#ifndef NATFEATS_H
#define NATFEATS_H

#include "tos.h"

/* The NatFeats opcodes expect a C call frame: arguments start at 4(sp),
 * above a return address. Inline, a dummy long stands in for it. */
static long nf_id(const char *name)
{
    register long r __asm__("d0");
    __asm__ volatile("move.l %1,-(%%sp)\n\tsubq.l #4,%%sp\n\t.short 0x7300\n\taddq.l #8,%%sp"
                     : "=r"(r) : "a"(name) : "d1", "a0", "a1", "cc", "memory");
    return r;
}

static long nf_shutdown_super(void)
{
    long id = nf_id("NF_SHUTDOWN");
    if (id)
        __asm__ volatile("move.l %0,-(%%sp)\n\tsubq.l #4,%%sp\n\t.short 0x7301\n\taddq.l #8,%%sp"
                         : : "d"(id) : "d0", "d1", "a0", "a1", "cc", "memory");
    return 0;
}

/* Must run in supervisor mode. */
static void nf_shutdown(void) { Supexec(nf_shutdown_super); }

#endif
