#include "text.h"

#include "rt.h"

/* GEM font header fields used (offsets in bytes) */
#define FH_FIRST 36   /* first character code */
#define FH_LAST 38    /* last character code */
#define FH_OFF 72     /* pointer to the character offset table */
#define FH_DATA 76    /* pointer to the glyph form */
#define FH_WIDTH 80   /* form width in bytes */
#define FH_HEIGHT 82  /* form height in lines */

typedef struct {
    const unsigned char *data;
    short first, last, stride, height, width;
} font_t;

static font_t big, small;
static const unsigned char *font;
static short first, last, stride, height, width;
/* The 6x6 font packs its glyphs at 6-pixel offsets in the form; they are
 * unpacked here, one left-aligned byte per glyph row, like the others. */
static unsigned char small_bits[256 * 6];

static const unsigned char *const *linea_fonts(void)
{
    register const unsigned char *const *a1 __asm__("a1");
    __asm__ volatile(".short 0xa000" : "=r"(a1) : : "d0", "d1", "d2", "a0", "a2", "cc", "memory");
    return a1;  /* 6x6, 8x8, 8x16 font headers */
}

static int header(const unsigned char *h, font_t *f)
{
    if (!h) return -1;
    f->first = *(const short *)(h + FH_FIRST);
    f->last = *(const short *)(h + FH_LAST);
    f->data = *(const unsigned char *const *)(h + FH_DATA);
    f->stride = *(const short *)(h + FH_WIDTH);
    f->height = *(const short *)(h + FH_HEIGHT);
    f->width = 8;
    return f->data && f->stride > 0 && f->last >= f->first && f->last - f->first < 256 ? 0 : -1;
}

/* The 6x6 font into small_bits, through its offset table */
static int unpack6(const unsigned char *h)
{
    const unsigned short *off;
    short i, r, n;
    if (header(h, &small) || small.height != 6) return -1;
    off = *(const unsigned short *const *)(h + FH_OFF);
    if (!off) return -1;
    n = small.last - small.first + 1;
    for (i = 0; i < n; i++) {
        unsigned short o = off[i];
        for (r = 0; r < 6; r++) {
            const unsigned char *b = small.data + mulu16((unsigned short)r, (unsigned short)small.stride) + (o >> 3);
            unsigned short w = (unsigned short)((b[0] << 8) | b[1]);
            small_bits[mulu16((unsigned short)r, (unsigned short)n) + i] = (unsigned char)((w << (o & 7)) >> 8) & 0xfc;
        }
    }
    small.data = small_bits;
    small.stride = n;
    small.width = 6;
    return 0;
}

int text_init(const screen_t *s)
{
    const unsigned char *const *h = linea_fonts();
    if (s->rez == REZ_HIGH) {
        if (header(h[2], &big) || header(h[1], &small) || big.height != 16 || small.height != 8) return -1;
    } else {
        if (header(h[1], &big) || big.height != 8 || unpack6(h[0])) return -1;
    }
    text_small(0);
    return 0;
}

void text_small(int on)
{
    const font_t *f = on ? &small : &big;
    font = f->data;
    first = f->first;
    last = f->last;
    stride = f->stride;
    height = f->height;
    width = f->width;
}

short text_height(void) { return height; }

short text_cell(void) { return width; }

short text_width(const char *str) { return (short)(strlen(str) * width); }

const unsigned char *text_font(short *f, short *l, short *st)
{
    *f = first;
    *l = last;
    *st = stride;
    return font;
}

/* Per-plane action for a string, fixed before any pixel is touched:
 * ink pixels take the foreground's bit, cell pixels outside the ink take
 * the background's (opaque only). */
typedef struct {
    short planes;
    unsigned short fg[4], bg[4];   /* 0xffff or 0 per plane */
    short opaque;
    short or_plane;              /* TEXT_OR with a single plane: its index, else -1 */
    short or_mode;
} pen_t;

#define MERGE_T(k) w[k] = (w[k] & keep) | (ink & pn->fg[k])
#define MERGE_O(k) w[k] = (w[k] & keep) | (ink & pn->fg[k]) | (paper & pn->bg[k])

/* Unrolled per plane count: this runs for every row of every glyph. */
static inline __attribute__((always_inline)) void merge(unsigned short *w, const pen_t *pn,
                                                         unsigned short ink, unsigned short cell)
{
    if (pn->or_plane >= 0) {
        w[pn->or_plane] |= ink;
        return;
    }
    if (pn->or_mode) {
        switch (pn->planes) {
        case 4: w[0] |= ink & pn->fg[0]; w[1] |= ink & pn->fg[1];
                w[2] |= ink & pn->fg[2]; w[3] |= ink & pn->fg[3]; break;
        case 2: w[0] |= ink & pn->fg[0]; w[1] |= ink & pn->fg[1]; break;
        default: w[0] |= ink & pn->fg[0]; break;
        }
        return;
    }
    if (pn->opaque) {
        unsigned short keep = (unsigned short)~cell, paper = cell & (unsigned short)~ink;
        switch (pn->planes) {
        case 4: MERGE_O(0); MERGE_O(1); MERGE_O(2); MERGE_O(3); break;
        case 2: MERGE_O(0); MERGE_O(1); break;
        default: MERGE_O(0); break;
        }
    } else {
        unsigned short keep = (unsigned short)~ink;
        switch (pn->planes) {
        case 4: MERGE_T(0); MERGE_T(1); MERGE_T(2); MERGE_T(3); break;
        case 2: MERGE_T(0); MERGE_T(1); break;
        default: MERGE_T(0); break;
        }
    }
}

void text_draw(screen_t *s, short x, short y, const char *str, short fg, short bg)
{
    pen_t pn;
    short p, lwords = s->line_bytes / 2, r0, r1;

    /* Rows inside the screen, once for the whole string */
    r0 = y < 0 ? -y : 0;
    r1 = y + height > s->height ? s->height - y : height;
    if (r0 >= r1) return;

    /* A single-plane colour in TEXT_OR mode: which plane */
    pn.or_plane = -1;
    if (bg == TEXT_OR)
        for (p = 0; p < s->planes; p++)
            if (fg == 1 << p) pn.or_plane = p;

    /* Fast path: OR into one plane at a byte-aligned x, wholly on screen.
     * Each glyph row is then one byte ORed into the plane: no shifts, no
     * masks. acdraw puts labels at multiples of 8 to hit this. */
    if (pn.or_plane >= 0 && x >= 0 && !(x & 7) && width == 8) {
        unsigned char *row0 = s->base + mulu16((unsigned short)(y + r0), (unsigned short)s->line_bytes) +
                              (pn.or_plane << 1);
        short lb = s->line_bytes, n = r1 - r0;
        for (; *str && x + TEXT_WIDTH <= s->width; str++, x += TEXT_WIDTH) {
            unsigned char ch = (unsigned char)*str;
            const unsigned char *g;
            unsigned char *b;
            short r;
            if (ch < first || ch > last) ch = '?';
            g = font + (ch - first) + mulu16((unsigned short)r0, (unsigned short)stride);
            b = row0 + (((x >> 4) << s->plane_shift) << 1) + ((x >> 3) & 1);
            for (r = n; r; r--, g += stride, b += lb) *b |= *g;
        }
        if (!*str) return;
    }

    /* OR at any x, wholly on screen (the small font, panel text): a row at
     * a time, the glyphs' bits shifted into a long and ORed in a word at a
     * time into the colour's planes. The same pixels as the path below. */
    if (bg == TEXT_OR && x >= 0 && x + (short)strlen(str) * width <= s->width) {
        short pl[4], np = 0, r, wd = width, lo = first, hi = last, sh = 8 - width;
        short step = s->planes;
        const unsigned char *fnt = font;
        for (p = 0; p < s->planes; p++)
            if ((fg >> p) & 1) pl[np++] = p;
        for (r = r0; r < r1; r++) {
            unsigned short *w = (unsigned short *)(s->base + mulu16((unsigned short)(y + r),
                                                                   (unsigned short)s->line_bytes)) +
                                ((x >> 4) << s->plane_shift);
            const unsigned char *g = fnt + mulu16((unsigned short)r, (unsigned short)stride) - lo;
            unsigned long acc = 0;
            short nb = x & 15, k;
            const char *c;
            unsigned short word;
            for (c = str; *c; c++) {
                unsigned short ch = (unsigned char)*c;
                if (ch < (unsigned short)lo || ch > (unsigned short)hi) ch = '?';
                acc = (acc << wd) | (unsigned short)(g[ch] >> sh);
                nb += wd;
                if (nb >= 16) {
                    nb -= 16;
                    word = (unsigned short)(acc >> nb);
                    if (word)
                        for (k = 0; k < np; k++) w[pl[k]] |= word;
                    w += step;
                }
            }
            word = (unsigned short)(acc << (16 - nb));
            if (nb && word)
                for (k = 0; k < np; k++) w[pl[k]] |= word;
        }
        return;
    }

    pn.planes = s->planes;
    pn.or_mode = bg == TEXT_OR;
    pn.opaque = bg >= 0;
    for (p = 0; p < 4; p++) {
        pn.fg[p] = (fg >> p) & 1 ? 0xffff : 0;
        pn.bg[p] = pn.opaque && ((bg >> p) & 1) ? 0xffff : 0;
    }

    for (; *str; str++, x += width) {
        unsigned char ch = (unsigned char)*str;
        const unsigned char *g;
        unsigned short cell = (unsigned short)(0xff00 >> width) & 0xff, *w;
        short r, off, shift, split;
        if (x <= -width) continue;
        if (x >= s->width) break;
        if (ch < first || ch > last) ch = '?';
        g = font + (ch - first) + mulu16((unsigned short)r0, (unsigned short)stride);
        /* Trim the columns outside the screen */
        if (x < 0) cell &= 0xff >> -x;
        else if (x + 8 > s->width) cell &= (unsigned short)(0xff << (x + 8 - s->width)) & 0xff;
        w = (unsigned short *)(s->base + mulu16((unsigned short)(y + r0), (unsigned short)s->line_bytes));
        off = x & 15;
        if (x < 0) {
            shift = 8 - x;            /* whole cell in group 0, shifted left */
            split = 0;
        } else {
            w += (x >> 4) << s->plane_shift;
            shift = 8 - off;          /* negative: the cell straddles two groups */
            split = off > 8 && (x >> 4) + 1 < s->width / 16;
        }
        for (r = r0; r < r1; r++, g += stride, w += lwords) {
            unsigned short bits = *g & cell;
            if (!bits && !pn.opaque) continue;   /* blank row: nothing to do */
            if (shift >= 0) {
                merge(w, &pn, (unsigned short)(bits << shift), (unsigned short)(cell << shift));
            } else {
                merge(w, &pn, bits >> -shift, cell >> -shift);
                if (split)
                    merge(w + pn.planes, &pn, (unsigned short)(bits << (16 + shift)),
                          (unsigned short)(cell << (16 + shift)));
            }
        }
    }
}
