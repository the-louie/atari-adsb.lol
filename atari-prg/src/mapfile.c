#include "mapfile.h"

#include "proto.h"

#ifndef HOST_TEST
#include "rt.h"
#include "tos.h"
#else
#include <string.h>
#endif

#define HEADER 18

/* v2 in place: validate every length before trusting it, and on the host
 * swap each 16-bit field (the 68000 reads them natively). */
static int little(void)
{
    static const unsigned short one = 1;
    return *(const unsigned char *)&one;
}

static void swap16(unsigned char *p)
{
    unsigned char t = p[0];
    p[0] = p[1];
    p[1] = t;
}

/* A point list at p: u16 n, n x (i16, i16). Returns the end, or 0. */
static unsigned char *walk_points(unsigned char *p, const unsigned char *end, int sw)
{
    unsigned short n, i;
    if (p + 2 > end) return 0;
    n = rd16(p);
    if (p + 2 + 4UL * n > end) return 0;
    if (sw) {
        swap16(p);
        for (i = 0; i < 2 * n; i++) swap16(p + 2 + 2 * i);
    }
    return p + 2 + 4UL * n;
}

/* One v2 section at sec (its 8-byte header, then plen bytes): validated,
 * swapped on the host, and added to m */
static int parse_section(unsigned char *sec, unsigned long plen, int sw, map_t *m)
{
    unsigned char *p = sec + 8, *end = p + plen;
    unsigned short n, k;
    if ((plen & 1) || plen < 2) return MAP_ETRUNC;
    n = rd16(p);
    if (m->nsect < MAP_MAX_SECT) {
        map_sect_t *st = &m->sect[m->nsect++];
        st->kind = sec[0];
        st->level = sec[1];
        st->count = n;
        st->data = p + 2;
        st->len = plen - 2;
    }
    if (sw) swap16(p);
    p += 2;
    for (k = 0; k < n; k++) {
        switch (sec[0]) {
        case MS_LAND:
        case MS_LAKE: {
            unsigned short rings, r, b;
            if (p + 10 > end) return MAP_ETRUNC;
            rings = rd16(p);
            if (sw)
                for (b = 0; b < 5; b++) swap16(p + 2 * b);
            p += 10;
            for (r = 0; r < rings; r++)
                if (!(p = walk_points(p, end, sw))) return MAP_ETRUNC;
            break;
        }
        case MS_BORDER:
        case MS_COAST: {
            unsigned short b;
            if (p + 8 > end) return MAP_ETRUNC;
            if (sw)
                for (b = 0; b < 4; b++) swap16(p + 2 * b);   /* bounding box */
            if (!(p = walk_points(p + 8, end, sw))) return MAP_ETRUNC;
            break;
        }
        case MS_POINTS: {
            unsigned short nl;
            if (p + 6 > end) return MAP_ETRUNC;
            nl = p[1];
            if (sw) {
                swap16(p + 2);
                swap16(p + 4);
            }
            p += 6 + nl + (nl & 1);
            if (p > end) return MAP_ETRUNC;
            break;
        }
        case MS_PICTURE: {   /* one: rez, w, h, kx, ky, then the packed rows to the end */
            unsigned short b;
            if (n != 1 || p + 10 > end) return MAP_ETRUNC;
            if (sw)
                for (b = 0; b < 5; b++) swap16(p + 2 * b);
            p = end;
            break;
        }
        default:
            return MAP_EVERSION;
        }
    }
    return p == end ? MAP_OK : MAP_ETRUNC;
}

/* The v2 header fields; the sections follow at 20 */
static int header_v2(const unsigned char *buf, map_t *m)
{
    m->version = 2;
    m->flags = buf[5];
    m->lat6 = rd32s(buf + 6);
    m->lon6 = rd32s(buf + 10);
    m->unit_m = rd16(buf + 14);
    m->range_dam = rd16(buf + 16);
    m->nsect = 0;
    m->count = 0;
    m->points = 0;
    m->data = 0;
    m->name[0] = 0;
    return m->unit_m >= 10 && m->unit_m <= 10000 ? MAP_OK : MAP_EVERSION;   /* 10 m to 10 km */
}

/* The optional NAME trailer, if tail[0..n) ends the file with it */
static void name_trailer(const unsigned char *tail, unsigned long n, map_t *m)
{
    unsigned long i;
    for (i = 0; i + 5 <= n; i++)
        if (tail[i] == 'N' && tail[i + 1] == 'A' && tail[i + 2] == 'M' && tail[i + 3] == 'E' &&
            tail[i + 4] <= 40 && i + 5 + tail[i + 4] == n) {
            unsigned short k;
            for (k = 0; k < tail[i + 4]; k++) m->name[k] = (char)tail[i + 5 + k];
            m->name[k] = 0;
            return;
        }
}

static int parse_v2(unsigned char *buf, unsigned long len, map_t *m)
{
    unsigned long off = 20;
    unsigned short count, i;
    int rc, sw = little();
    if (len < 20) return MAP_ETRUNC;
    if ((rc = header_v2(buf, m)) != MAP_OK) return rc;
    count = rd16(buf + 18);
    for (i = 0; i < count; i++) {
        unsigned long plen;
        if (off + 8 > len) return MAP_ETRUNC;
        plen = rd32(buf + off + 4);
        if (off + 8 + plen > len) return MAP_ETRUNC;
        if ((rc = parse_section(buf + off, plen, sw, m)) != MAP_OK) return rc;
        off += 8 + plen;
    }
    name_trailer(buf + off, len - off, m);
    return MAP_OK;
}

int map_parse(unsigned char *buf, unsigned long len, map_t *m)
{
    unsigned long off = HEADER, words, i;
    unsigned short n;
    short *s;
    static const unsigned short one = 1;

    if (len < HEADER || buf[0] != 'A' || buf[1] != 'M' || buf[2] != 'A' || buf[3] != 'P')
        return MAP_EMAGIC;
    if (buf[4] == 2) return parse_v2(buf, len, m);
    if (buf[4] != 1) return MAP_EVERSION;
    m->version = 1;
    m->unit_m = 10;
    m->nsect = 0;
    m->flags = buf[5];
    m->lat6 = rd32s(buf + 6);
    m->lon6 = rd32s(buf + 10);
    m->range_dam = rd16(buf + 14);
    m->count = rd16(buf + 16);

    /* Walk once to check every length before trusting any of them */
    m->points = 0;
    for (i = 0; i < m->count; i++) {
        if (off + 2 > len) return MAP_ETRUNC;
        n = rd16(buf + off);
        off += 2 + 4UL * n;
        if (off > len) return MAP_ETRUNC;
        m->points += n;
    }

    /* Optional NAME trailer after the polylines */
    m->name[0] = 0;
    if (off + 5 <= len && buf[off] == 'N' && buf[off + 1] == 'A' && buf[off + 2] == 'M' &&
        buf[off + 3] == 'E') {
        unsigned short n = buf[off + 4];
        if (n <= 40 && off + 5 + n <= len) {
            for (i = 0; i < n; i++) m->name[i] = (char)buf[off + 5 + i];
            m->name[n] = 0;
        }
    }

    /* Big-endian shorts are native on the 68000; swap them elsewhere. */
    words = (off - HEADER) / 2;
    s = (short *)(buf + HEADER);
    if (*(const unsigned char *)&one)
        for (i = 0; i < words; i++) s[i] = (short)rd16((unsigned char *)&s[i]);
    m->data = s;

    m->minx = m->miny = 32767;
    m->maxx = m->maxy = -32768;
    for (i = 0; i < m->count; i++) {
        n = (unsigned short)*s++;
        for (; n; n--, s += 2) {
            if (s[0] < m->minx) m->minx = s[0];
            if (s[0] > m->maxx) m->maxx = s[0];
            if (s[1] < m->miny) m->miny = s[1];
            if (s[1] > m->maxy) m->maxy = s[1];
        }
    }
    return MAP_OK;
}

int map_matches(const map_t *m, long lat6, long lon6)
{
    long dlat = m->lat6 - lat6, dlon = m->lon6 - lon6;
    if (dlat < 0) dlat = -dlat;
    if (dlon < 0) dlon = -dlon;
    return dlat <= 1000 && dlon <= 1000;
}

/* The sections completed by the bytes in buf[0..m->pos): parsed and
 * added, as map_step and map_mem_add read on (returns 0, 1 when every
 * section is in, or a MAP_E error). Pictures for another resolution than
 * m->rez are skipped. */
static int took(map_t *m, int sw)
{
    unsigned char *buf = m->mem;
    int rc;
    while (m->left && m->off + 12 <= m->pos) {   /* every section now complete */
        unsigned long plen = rd32(buf + m->off + 4);
        if (m->off + 8 + plen > m->len) return MAP_ETRUNC;
        if (m->off + 8 + plen > m->pos) break;
        /* Pictures for other screens are not kept */
        if (buf[m->off] != MS_PICTURE || m->rez < 0 || rd16(buf + m->off + 10) == (unsigned short)m->rez)
            if ((rc = parse_section(buf + m->off, plen, sw, m)) != MAP_OK) return rc;
        m->off += 8 + plen;
        m->left--;
    }
    if (m->left && m->pos >= m->len) return MAP_ETRUNC;
    return m->left ? 0 : 1;
}

int map_mem_open(map_t *m, unsigned char *buf, unsigned long size, short rez)
{
    m->fh = -1;
    m->mem = buf;
    m->len = size;
    m->pos = 0;
    m->off = 20;
    m->left = 0;
    m->rez = rez;
    m->version = 0;
    m->name[0] = 0;
    return size >= 20 ? MAP_OK : MAP_ETRUNC;
}

int map_mem_add(map_t *m, const unsigned char *data, unsigned long n)
{
    unsigned char *buf = m->mem;
    int rc;
    if (m->pos + n > m->len) return MAP_ETRUNC;
    memcpy(buf + m->pos, data, n);
    m->pos += n;
    if (!m->version) {   /* the header, once its 20 bytes are in */
        if (m->pos < 20) return 0;
        if (buf[0] != 'A' || buf[1] != 'M' || buf[2] != 'A' || buf[3] != 'P') return MAP_EMAGIC;
        if (buf[4] != 2) {   /* v1: parsed whole at the end */
            m->version = buf[4];
        } else {
            if ((rc = header_v2(buf, m)) != MAP_OK) return rc;
            m->left = rd16(buf + 18);
        }
    }
    if (m->version != 2) {
        if (m->pos < m->len) return 0;
        rc = map_parse(buf, m->len, m);
        m->mem = buf;
        return rc == MAP_OK ? 1 : rc;
    }
    rc = took(m, little());
    if (rc == 1 && m->pos < m->len) return 0;   /* the NAME trailer is still to come */
    if (rc == 1) {   /* the name, from the end */
        unsigned long tail = m->len > 64 ? 64 : m->len - 20;
        name_trailer(buf + m->len - tail, tail, m);
    }
    return rc;
}

#ifndef HOST_TEST
/* Whole files for v1 maps; v2 maps a section at a time (map_step), so
 * the first ones can be drawn while the rest is still on the disk */
int map_open(const char *path, map_t *m, short rez)
{
    long h = Fopen(path, FO_READ), len;
    unsigned char *buf;
    int rc;

    m->fh = -1;
    m->mem = 0;
    if (h < 0) return MAP_ENOENT;
    len = Fseek(0, (short)h, 2);
    buf = (unsigned char *)Malloc(len + 1);   /* Malloc returns even addresses */
    if ((long)buf <= 0) {
        Fclose((short)h);
        return MAP_ENOMEM;
    }
    m->mem = buf;
    Fseek(0, (short)h, 0);
    if (len >= 20 && Fread((short)h, 20, buf) == 20 && buf[0] == 'A' && buf[1] == 'M' &&
        buf[2] == 'A' && buf[3] == 'P' && buf[4] == 2) {
        unsigned long tail = len > 64 ? 64 : (unsigned long)len - 20;
        if ((rc = header_v2(buf, m)) != MAP_OK) goto fail;
        /* The name first: it is the status line's */
        Fseek(len - (long)tail, (short)h, 0);
        if (Fread((short)h, (long)tail, buf + len - tail) != (long)tail) {
            rc = MAP_ETRUNC;
            goto fail;
        }
        name_trailer(buf + len - tail, tail, m);
        Fseek(0, (short)h, 0);   /* map_step reads on from the start */
        m->fh = h;
        m->len = (unsigned long)len;
        m->off = 20;
        m->left = rd16(buf + 18);
        m->pos = 0;
        m->rez = rez;
        return MAP_OK;
    }
    Fseek(0, (short)h, 0);
    rc = Fread((short)h, len, buf) == len ? map_parse(buf, (unsigned long)len, m) : MAP_ETRUNC;
    Fclose((short)h);
    if (rc != MAP_OK) goto freed;
    return MAP_OK;
fail:
    Fclose((short)h);
freed:
    Mfree(buf);
    m->mem = 0;
    return rc;
}

int map_step(map_t *m, long max)
{
    unsigned char *buf = m->mem;
    long n = (long)(m->len - m->pos);
    int rc;
    if (m->fh < 0) return 1;
    /* Straight on from the start of the file, whole clusters at a time:
     * TOS then reads sectors straight into place, a track per turn */
    if (n > max) n = max;
    if (n > 0 && Fread((short)m->fh, n, buf + m->pos) != n) return MAP_ETRUNC;
    m->pos += (unsigned long)n;
    if ((rc = took(m, 0)) != 1) return rc;
    Fclose((short)m->fh);
    m->fh = -1;
    return 1;
}

int map_finish(map_t *m)
{
    int rc;
    while ((rc = map_step(m, 32768L)) == 0) {}   /* 32 KB: whole clusters */
    return rc == 1 ? MAP_OK : rc;
}

int map_load(const char *path, map_t *m)
{
    int rc = map_open(path, m, -1);
    if (rc == MAP_OK && (rc = map_finish(m)) != MAP_OK) map_free(m);
    return rc;
}

void map_free(map_t *m)
{
    if (m->fh >= 0) Fclose((short)m->fh);
    m->fh = -1;
    if (m->mem) Mfree(m->mem);
    m->mem = 0;
}
#endif
