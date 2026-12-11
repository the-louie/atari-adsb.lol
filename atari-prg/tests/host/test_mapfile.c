/* mapfile.c on the host: dist/STHLM.MAP parses with the counts mkmap.py
 * reported, and damaged files are refused. */
#include <stdlib.h>
#include <string.h>

#include "../../src/mapfile.c"
#include "check.h"

static unsigned char *slurp(const char *path, long *len)
{
    FILE *f = fopen(path, "rb");
    unsigned char *b;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    *len = ftell(f);
    rewind(f);
    b = malloc(*len + 1);
    if (fread(b, 1, *len, f) != (size_t)*len) *len = -1;
    fclose(f);
    return b;
}

int main(void)
{
    long len = 0;
    unsigned char *b = slurp("dist/STHLM.MAP", &len), *c;
    map_t m;
    const short *s;
    unsigned long pts = 0;
    int i;

    CHECK(b != NULL && len == 11332);
    if (!b) return CHECK_DONE();
    c = malloc(len);
    memcpy(c, b, len);

    CHECK(map_parse(b, len, &m) == MAP_OK);
    CHECK(m.lat6 == 59329300 && m.lon6 == 18068600 && m.range_dam == 20000);
    CHECK(m.count == 121 && m.points == 2768);
    CHECK(m.flags == 1);
    CHECK(m.minx >= -32000 && m.maxx <= 32000 && m.miny >= -32000 && m.maxy <= 32000);
    /* Walk it the way the renderer will */
    for (s = m.data, i = 0; i < m.count; i++) {
        unsigned short n = (unsigned short)*s++;
        CHECK(n >= 2);
        pts += n;
        s += 2 * n;
    }
    CHECK(pts == 2768 && (const unsigned char *)s == b + len);

    CHECK(m.name[0] == 0);   /* STHLM.MAP predates the NAME trailer */
    CHECK(map_matches(&m, 59329300, 18068600));
    CHECK(map_matches(&m, 59330300, 18067600));      /* 0.001 deg off: fine */
    CHECK(!map_matches(&m, 59330301, 18068600));
    CHECK(!map_matches(&m, 57708870, 11974560));     /* Gothenburg */

    {   /* With a NAME trailer; a trailer claiming too much is ignored */
        unsigned char *t = malloc(len + 30);
        memcpy(t, c, len);
        memcpy(t + len, "NAME\x15" "ARN Stockholm-Arlanda", 26);
        CHECK(map_parse(t, len + 26, &m) == MAP_OK && strcmp(m.name, "ARN Stockholm-Arlanda") == 0);
        CHECK(m.count == 121 && m.points == 2768);
        memcpy(t, c, len);
        memcpy(t + len, "NAME\x28" "short", 10);
        CHECK(map_parse(t, len + 10, &m) == MAP_OK && m.name[0] == 0);
        free(t);
    }

    {   /* v2, as written by utils/maps/mapv2.py */
        long l2 = 0;
        unsigned char *v = slurp("build/SAMPLE2.MAP", &l2);
        map_t m2;
        const short *p;
        CHECK(v != NULL);
        if (v) {
            CHECK(map_parse(v, l2, &m2) == MAP_OK);
            CHECK(m2.version == 2 && m2.unit_m == 100 && m2.range_dam == 7700 && m2.nsect == 5);
            CHECK(m2.lat6 == 62000000 && strcmp(m2.name, "Sample") == 0);
            CHECK(m2.sect[1].kind == MS_LAND && m2.sect[1].level == ML_DETAIL && m2.sect[1].count == 1);
            p = (const short *)m2.sect[1].data;
            CHECK(p[0] == 2 && p[1] == -3000 && p[4] == 2000);     /* rings, bbox */
            CHECK(p[5] == 5 && p[6] == -3000 && p[7] == -2000);    /* first ring */
            CHECK(m2.sect[4].kind == MS_POINTS && m2.sect[4].count == 2);
            {
                const unsigned char *q = m2.sect[4].data;
                CHECK(q[0] == 1 && q[1] == 3 && ((const short *)q)[1] == 100 && memcmp(q + 6, "ARN", 3) == 0);
            }
            v[l2 - 12] ^= 0xff;   /* damage a length: must not crash, may refuse */
            (void)map_parse(v, l2 - 20, &m2);
            free(v);
        }
    }

    {   /* dist/SWEDEN.MAP from mksweden.py */
        long ls = 0;
        unsigned char *v = slurp("dist/SWEDEN.MAP", &ls);
        map_t ms;
        unsigned short i, airports = 0, pictures = 0;
        CHECK(v != NULL);
        if (v) {
            CHECK(map_parse(v, ls, &ms) == MAP_OK);
            CHECK(ms.version == 2 && ms.unit_m == 100 && ms.range_dam == 7800 && ms.nsect == 14);
            CHECK(strcmp(ms.name, "Sweden") == 0);
            for (i = 0; i < ms.nsect; i++)
                if (ms.sect[i].kind == MS_POINTS) {
                    const unsigned char *q = ms.sect[i].data;
                    unsigned short k;
                    for (k = 0; k < ms.sect[i].count; k++) {
                        airports += q[0] == 1;
                        q += 6 + q[1] + (q[1] & 1);
                    }
                }
            CHECK(airports == 38);
            /* The overview pre-drawn for ST Low, Medium and High */
            for (i = 0; i < ms.nsect; i++)
                if (ms.sect[i].kind == MS_PICTURE) {
                    const short *h = (const short *)ms.sect[i].data;
                    CHECK(ms.sect[i].count == 1 && h[0] == pictures);
                    /* the map area: the screen less the side panel and status line */
                    CHECK(h[1] == (pictures ? 480 : 240) && h[2] == (pictures == 2 ? 382 : 190));
                    CHECK(ms.sect[i].len > 10);
                    pictures++;
                }
            CHECK(pictures == 3);
            free(v);
        }
    }

    {   /* SWEDEN.MAP arriving 1000 bytes at a time (a download): the same
         * sections as parsed whole, ready as soon as their bytes are in;
         * the picture for one resolution kept, the name at the end */
        long ls = 0;
        unsigned char *v = slurp("dist/SWEDEN.MAP", &ls), *mem;
        map_t mw, mm;
        unsigned long at = 0;
        int rc = 0, early = 0;
        unsigned short i;
        CHECK(v != NULL);
        if (v) {
            mem = malloc(ls + 1);
            CHECK(map_mem_open(&mm, mem, ls, 0) == MAP_OK);
            while (at < (unsigned long)ls && rc == 0) {
                unsigned long n = ls - at < 1000 ? ls - at : 1000;
                rc = map_mem_add(&mm, v + at, n);
                at += n;
                if (rc == 0 && mm.nsect == 2 && !early) early = at < (unsigned long)ls / 2;
            }
            CHECK(rc == 1 && at == (unsigned long)ls);
            CHECK(early);   /* points and the picture long before the end */
            CHECK(map_parse(v, ls, &mw) == MAP_OK);
            CHECK(mm.nsect == mw.nsect - 2 && strcmp(mm.name, "Sweden") == 0);   /* 2 pictures dropped */
            CHECK(mm.lat6 == mw.lat6 && mm.range_dam == mw.range_dam);
            for (i = 0; i < mm.nsect; i++) {   /* same order but the two other pictures */
                unsigned short k = i < 2 ? i : i + 2;
                CHECK(mm.sect[i].kind == mw.sect[k].kind && mm.sect[i].count == mw.sect[k].count &&
                      mm.sect[i].len == mw.sect[k].len &&
                      memcmp(mm.sect[i].data, mw.sect[k].data, mm.sect[i].len) == 0);
            }
            CHECK(map_mem_add(&mm, v, 1) == MAP_ETRUNC);   /* nothing past the end */
            CHECK(map_mem_open(&mm, mem, ls, 0) == MAP_OK && map_mem_add(&mm, (const unsigned char *)"XMAP-garbage-garbage", 20) == MAP_EMAGIC);
            free(mem);
            free(v);
        }
    }

    memcpy(b, c, len);
    b[0] = 'X';
    CHECK(map_parse(b, len, &m) == MAP_EMAGIC);
    memcpy(b, c, len);
    b[4] = 2;
    CHECK(map_parse(b, len, &m) == MAP_EVERSION);
    memcpy(b, c, len);
    CHECK(map_parse(b, len - 1, &m) == MAP_ETRUNC);
    CHECK(map_parse(b, 17, &m) == MAP_EMAGIC);
    b[17] = 200;  /* claim more polylines than the file holds */
    CHECK(map_parse(b, len, &m) == MAP_ETRUNC);
    return CHECK_DONE();
}
