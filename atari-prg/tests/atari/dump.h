/* Test-only screen dump: writes what the shifter shows to a file that
 * tools/scrdump.py decodes (and tools/scr2png.py turns into a PNG).
 *
 *   "SCR1"  u16 rez  u16 palette[16]  u8 pixels[32000]   (big-endian) */
#ifndef DUMP_H
#define DUMP_H

#include "tos.h"

static int dump_screen(const char *path)
{
    unsigned char hdr[4 + 2 + 32];
    short rez = Getrez();
    long h;
    int i;

    hdr[0] = 'S'; hdr[1] = 'C'; hdr[2] = 'R'; hdr[3] = '1';
    hdr[4] = 0;
    hdr[5] = (unsigned char)rez;
    for (i = 0; i < 16; i++) {
        short c = (short)Setcolor(i, -1);
        hdr[6 + 2 * i] = (unsigned char)(c >> 8);
        hdr[7 + 2 * i] = (unsigned char)c;
    }
    h = Fcreate(path, 0);
    if (h < 0) return -1;
    Fwrite((short)h, sizeof hdr, hdr);
    Fwrite((short)h, 32000L, Physbase());
    Fclose((short)h);
    return 0;
}

#endif
