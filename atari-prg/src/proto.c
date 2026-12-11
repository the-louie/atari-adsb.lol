#include "proto.h"

#include "rt.h"

/* A byte at a time from a table built on first use (512 bytes): the
 * bitwise loop was a third of reading a traffic update */
static unsigned short crc_table[256];

unsigned short proto_crc16(const unsigned char *p, unsigned short n, unsigned short crc)
{
    if (!crc_table[1]) {
        unsigned short b, c;
        int i;
        for (b = 0; b < 256; b++) {
            c = (unsigned short)(b << 8);
            for (i = 0; i < 8; i++) c = c & 0x8000 ? (unsigned short)(c << 1) ^ 0x1021 : (unsigned short)(c << 1);
            crc_table[b] = c;
        }
    }
    while (n--) crc = (unsigned short)(crc << 8) ^ crc_table[(crc >> 8) ^ *p++];
    return crc;
}

void pw_begin(pwriter *w, unsigned char *buf, unsigned char type)
{
    w->buf = buf;
    w->len = 0;
    w->overflow = 0;
    buf[0] = 'A';
    buf[1] = 'D';
    buf[2] = PROTO_VERSION;
    buf[3] = type;
}

void pw_u8(pwriter *w, unsigned char v)
{
    if (w->len >= PROTO_MAX_PAYLOAD) {
        w->overflow = 1;
        return;
    }
    w->buf[PROTO_HEADER + w->len++] = v;
}

void pw_u16(pwriter *w, unsigned short v)
{
    pw_u8(w, v >> 8);
    pw_u8(w, v);
}

void pw_u32(pwriter *w, unsigned long v)
{
    pw_u16(w, v >> 16);
    pw_u16(w, v);
}

void pw_bytes(pwriter *w, const void *p, unsigned short n)
{
    const unsigned char *b = p;
    while (n--) pw_u8(w, *b++);
}

unsigned short pw_finish(pwriter *w)
{
    unsigned short crc;
    w->buf[4] = w->len >> 8;
    w->buf[5] = w->len;
    crc = proto_crc16(w->buf + 3, 3 + w->len, 0xFFFF);
    w->buf[PROTO_HEADER + w->len] = crc >> 8;
    w->buf[PROTO_HEADER + w->len + 1] = crc;
    return PROTO_HEADER + w->len + PROTO_TRAILER;
}

static void drop(pparser *p, unsigned short n)
{
    if (n >= p->len) {
        p->len = 0;
        return;
    }
    memmove(p->buf, p->buf + n, p->len - n);
    p->len -= n;
}

/* Bytes thrown away while looking for a frame, counted (pparser.skipped) */
static void skip(pparser *p, unsigned short n)
{
    p->skipped += n < p->len ? n : p->len;
    drop(p, n);
}

void pp_init(pparser *p, unsigned long stale_after)
{
    p->len = 0;
    p->frame_len = 0;
    p->last = 0;
    p->stale_after = stale_after;
    p->crc_errors = 0;
    p->skipped = 0;
}

void pp_feed(pparser *p, unsigned char b, unsigned long now)
{
    /* pp_next runs after every byte, so a full buffer holds no valid frame */
    if (p->len == PROTO_MAX_FRAME) skip(p, 1);
    p->buf[p->len++] = b;
    p->last = now;
}

unsigned short pp_feed_n(pparser *p, const unsigned char *b, unsigned short n, unsigned long now)
{
    unsigned short room;
    if (!n) return 0;
    if (p->len == PROTO_MAX_FRAME) skip(p, 1);   /* as pp_feed: no frame fits, resync */
    room = PROTO_MAX_FRAME - p->len;
    if (n > room) n = room;
    memcpy(p->buf + p->len, b, n);
    p->len += n;
    p->last = now;
    return n;
}

void pp_poll(pparser *p, unsigned long now)
{
    if (p->len && now - p->last > p->stale_after) skip(p, 1);
}

int pp_next(pparser *p)
{
    unsigned long total;
    for (;;) {
        if (p->len >= 1 && p->buf[0] != 'A') {   /* to the next 'A' at once, not a byte a time */
            unsigned short k = 1;
            while (k < p->len && p->buf[k] != 'A') k++;
            skip(p, k);
            continue;
        }
        if (p->len >= 2 && p->buf[1] != 'D') { skip(p, 1); continue; }
        /* Cheap checks before the CRC: out of step, every "AD" in the data
         * is a candidate, and a CRC over up to 2 KB each fell behind the
         * line for good (t_click hung in ST High). Versions 1-15 still
         * frame, so a foreign one can be reported. */
        if (p->len >= 3 && (p->buf[2] == 0 || p->buf[2] > 15)) { skip(p, 1); continue; }
        if (p->len >= 4 && (p->buf[3] & 0x7f) > 0x1f) { skip(p, 1); continue; }   /* types 0x00-0x1f, 0x80-0x9f */
        if (p->len < PROTO_HEADER) return 0;
        total = (unsigned long)PROTO_HEADER + rd16(p->buf + 4) + PROTO_TRAILER;
        if (total > PROTO_MAX_FRAME) { skip(p, 1); continue; }
        if (p->len < total) return 0;
        if (proto_crc16(p->buf + 3, (unsigned short)(total - 3 - PROTO_TRAILER), 0xFFFF) !=
            rd16(p->buf + total - PROTO_TRAILER)) {
            p->crc_errors++;
            skip(p, 1);
            continue;
        }
        p->frame_len = (unsigned short)total;
        return 1;
    }
}

void pp_consume(pparser *p)
{
    drop(p, p->frame_len);
    p->frame_len = 0;
}
