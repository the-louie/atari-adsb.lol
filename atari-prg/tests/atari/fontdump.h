/* Test helper: write the fonts text.c uses to C:\\FONT.BIN and C:\\SMALL.BIN
 * (tools/fontref.py). */
#ifndef FONTDUMP_H
#define FONTDUMP_H

#include "text.h"
#include "tos.h"

static void dump_one(const char *name)
{
    short first, last, stride, h = text_height(), w = text_cell();
    const unsigned char *f = text_font(&first, &last, &stride);
    unsigned char hdr[10];
    long fh;
    hdr[0] = first >> 8; hdr[1] = first; hdr[2] = last >> 8; hdr[3] = last;
    hdr[4] = stride >> 8; hdr[5] = stride; hdr[6] = h >> 8; hdr[7] = h;
    hdr[8] = w >> 8; hdr[9] = w;
    fh = Fcreate(name, 0);
    Fwrite((short)fh, 10, hdr);
    Fwrite((short)fh, (long)stride * h, f);
    Fclose((short)fh);
}

static void dump_font(void)
{
    dump_one("C:\\FONT.BIN");
    text_small(1);
    dump_one("C:\\SMALL.BIN");
    text_small(0);
}

#endif
