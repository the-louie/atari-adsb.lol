/* Line clipping to a rectangle in map space (int16 decametres). */
#ifndef CLIP_H
#define CLIP_H

typedef struct {
    short x0, y0, x1, y1;   /* inclusive */
} cliprect;

/* Clips the segment in place; returns 0 if none of it is inside. All
 * coordinates, the rectangle's included, are int16 like the .MAP data. */
int clip_line(short *ax, short *ay, short *bx, short *by, const cliprect *r);

#endif
