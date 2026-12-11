/* mapdl.c on the host against a fake ESP32 serving dist/SWEDEN.MAP: the
 * list in pages, the map window by window, a lost frame asked again, a
 * silent ESP32 asked again, and the cache name. */
#include <stdlib.h>
#include <string.h>

#include "../../src/mapfile.c"
#include "../../src/mapdl.c"
#include "../../src/proto.c"
#include "check.h"

static unsigned char *file;
static long file_len;
static unsigned char last_type, last[16];
static int sends, drop_next;   /* drop_next: lose the MAPDATA frame at this offset once */
static mapdl_t dl;

static void send(unsigned char type, const unsigned char *p, unsigned short len)
{
    last_type = type;
    memcpy(last, p, len);
    sends++;
}

/* Answers what was sent last, as the ESP32 would */
static void serve(unsigned long now)
{
    unsigned char f[1100];
    if (last_type == CMD_MAPLIST) {   /* 20 maps, 16 to a page: "M00".."M18" and "Sweden" */
        unsigned short first = rd16(last), n = first < 20 ? (20 - first > 16 ? 16 : 20 - first) : 0, i, at = 5;
        f[0] = 0; f[1] = 20; f[2] = first >> 8; f[3] = (unsigned char)first; f[4] = (unsigned char)n;
        for (i = first; i < first + n; i++) {
            const char *name = i == 19 ? "Sweden" : "M00";
            unsigned char nl = (unsigned char)strlen(name);
            unsigned long size = i == 19 ? (unsigned long)file_len : 100;
            f[at] = 0; f[at + 1] = (unsigned char)i;
            f[at + 2] = size >> 24; f[at + 3] = size >> 16; f[at + 4] = size >> 8; f[at + 5] = size;
            f[at + 6] = 0x12; f[at + 7] = 0x34; f[at + 8] = 0xAB; f[at + 9] = (unsigned char)i;
            f[at + 10] = nl;
            memcpy(f + at + 11, name, nl);
            at += 11 + nl;
        }
        last_type = 0;
        mapdl_frame(&dl, F_MAPLIST, f, at, now);
    } else if (last_type == CMD_GETMAP) {
        unsigned long off = rd32(last + 2), end = off + rd16(last + 6), at;
        last_type = 0;
        for (at = off; at < end; at += 1024) {
            unsigned short n = end - at < 1024 ? (unsigned short)(end - at) : 1024;
            if (drop_next && at == (unsigned long)drop_next) {
                drop_next = 0;
                continue;
            }
            f[0] = last[0]; f[1] = last[1];
            f[2] = at >> 24; f[3] = at >> 16; f[4] = at >> 8; f[5] = (unsigned char)at;
            memcpy(f + 6, file + at, n);
            mapdl_frame(&dl, F_MAPDATA, f, n + 6, now);
        }
    }
}

int main(void)
{
    FILE *fp = fopen("dist/SWEDEN.MAP", "rb");
    map_t m;
    unsigned char *buf;
    const mapdl_entry *e;
    char name[20];
    unsigned long now = 1000;
    int guard = 0;

    CHECK(fp != NULL);
    if (!fp) return CHECK_DONE();
    fseek(fp, 0, SEEK_END);
    file_len = ftell(fp);
    rewind(fp);
    file = malloc(file_len);
    CHECK(fread(file, 1, file_len, fp) == (size_t)file_len);
    fclose(fp);

    mapdl_init(&dl, send);
    mapdl_list(&dl, now);
    while (dl.state == MD_LISTING && guard++ < 10) serve(now);
    CHECK(dl.state == MD_LISTED && dl.total == 20 && dl.have == 20 && sends == 2);   /* two pages */
    e = mapdl_find(&dl, "Sweden");
    CHECK(e && e->id == 19 && e->size == (unsigned long)file_len && e->crc == 0x1234AB13UL);
    CHECK(!mapdl_find(&dl, "Swede"));
    mapdl_cache_name(e, name);
    CHECK(!strcmp(name, "MAPS\\1234AB13.MAP"));

    buf = malloc(file_len);
    drop_next = 3 * 4096 + 2048;   /* a frame lost in the fourth window */
    CHECK(mapdl_get(&dl, e, &m, buf, 0, now) == MAP_OK);
    for (guard = 0; dl.state == MD_LOADING && guard < 1000; guard++) {
        serve(now);
        if (!last_type) {   /* nothing asked: the ESP32 went quiet, time passes */
            now += MAPDL_RETRY + 1;
            mapdl_poll(&dl, now);
        }
    }
    CHECK(dl.state == MD_DONE && dl.next == (unsigned long)file_len);
    CHECK(m.nsect == 12 && !strcmp(m.name, "Sweden"));
    CHECK(dl.retries == 0);   /* the gap was noticed at the window's end, not by the clock */

    /* A silent ESP32: the window is asked again after MAPDL_RETRY */
    CHECK(mapdl_get(&dl, e, &m, buf, 0, now) == MAP_OK);
    last_type = 0;   /* its request is lost */
    mapdl_poll(&dl, now + MAPDL_RETRY);
    CHECK(last_type == 0);
    mapdl_poll(&dl, now + MAPDL_RETRY + 1);
    CHECK(last_type == CMD_GETMAP && rd32(last + 2) == 0 && dl.retries == 1);
    free(buf);
    free(file);
    return CHECK_DONE();
}
