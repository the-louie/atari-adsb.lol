#include "mapdl.h"

#include "proto.h"

#ifndef HOST_TEST
#include "rt.h"
#include "tos.h"
#else
#include <string.h>
#endif

void mapdl_init(mapdl_t *d, void (*send)(unsigned char, const unsigned char *, unsigned short))
{
    memset(d, 0, sizeof *d);
    d->send = send;
}

static void ask_list(mapdl_t *d, unsigned short first)
{
    unsigned char p[2];
    p[0] = (unsigned char)(first >> 8);
    p[1] = (unsigned char)first;
    d->send(CMD_MAPLIST, p, sizeof p);
}

void mapdl_list(mapdl_t *d, unsigned long now)
{
    d->state = MD_LISTING;
    d->have = d->total = 0;
    d->last = now;
    ask_list(d, 0);
}

/* The next window, from the first byte still missing */
static void ask_window(mapdl_t *d, unsigned long now)
{
    unsigned char p[8];
    unsigned long n = d->want.size - d->next;
    if (n > MAPDL_WINDOW) n = MAPDL_WINDOW;
    d->window_end = d->next + n;
    p[0] = (unsigned char)(d->want.id >> 8);
    p[1] = (unsigned char)d->want.id;
    p[2] = (unsigned char)(d->next >> 24);
    p[3] = (unsigned char)(d->next >> 16);
    p[4] = (unsigned char)(d->next >> 8);
    p[5] = (unsigned char)d->next;
    p[6] = (unsigned char)(n >> 8);
    p[7] = (unsigned char)n;
    d->send(CMD_GETMAP, p, sizeof p);
    d->last = now;
}

int mapdl_get(mapdl_t *d, const mapdl_entry *e, map_t *m, unsigned char *buf, short rez, unsigned long now)
{
    int rc = map_mem_open(m, buf, e->size, rez);
    if (rc != MAP_OK) return rc;
    d->want = *e;
    d->m = m;
    d->next = 0;
    d->retries = 0;
    d->state = MD_LOADING;
    ask_window(d, now);
    return MAP_OK;
}

static int on_list(mapdl_t *d, const unsigned char *p, unsigned short len, unsigned long now)
{
    unsigned short i = 5, k, n;
    if (d->state != MD_LISTING || len < 5) return 0;
    d->total = rd16(p);
    n = p[4];
    if (rd16(p + 2) != d->have) return 0;   /* a page we did not ask for */
    for (k = 0; k < n && i + 11 <= len; k++) {
        unsigned char nl = p[i + 10];
        if (i + 11 + nl > len || nl > 40) break;
        if (d->have < MAPDL_MAX) {
            mapdl_entry *e = &d->list[d->have];
            e->id = rd16(p + i);
            e->size = rd32(p + i + 2);
            e->crc = rd32(p + i + 6);
            memcpy(e->name, p + i + 11, nl);
            e->name[nl] = 0;
        }
        d->have++;
        i += 11 + nl;
    }
    d->last = now;
    if (d->have < d->total && d->have < MAPDL_MAX && n) {
        ask_list(d, d->have);
        return 0;
    }
    if (d->have > MAPDL_MAX) d->have = MAPDL_MAX;
    d->state = MD_LISTED;
    return 1;
}

static int on_data(mapdl_t *d, const unsigned char *p, unsigned short len, unsigned long now)
{
    unsigned long off;
    unsigned short n;
    int rc, before;
    if (d->state != MD_LOADING || len < 6 || rd16(p) != d->want.id) return 0;
    off = rd32(p + 2);
    n = len - 6;
    d->last = now;
    if (off != d->next) {   /* a frame was lost: once this window is over, ask again */
        if (off + n >= d->window_end) ask_window(d, now);
        return 0;
    }
    before = d->m->nsect;
    rc = map_mem_add(d->m, p + 6, n);
    d->next += n;
    if (rc < 0) {
        d->state = MD_FAILED;
        return 1;
    }
    if (rc == 1) d->state = MD_DONE;
    else if (d->next >= d->window_end) ask_window(d, now);
    return d->m->nsect != before || rc == 1;
}

int mapdl_frame(mapdl_t *d, unsigned char type, const unsigned char *p, unsigned short len, unsigned long now)
{
    if (type == F_MAPLIST) return on_list(d, p, len, now);
    if (type == F_MAPDATA) return on_data(d, p, len, now);
    return 0;
}

void mapdl_poll(mapdl_t *d, unsigned long now)
{
    if ((long)(now - d->last) <= MAPDL_RETRY) return;
    if (d->state == MD_LOADING) {
        d->retries++;
        ask_window(d, now);
    } else if (d->state == MD_LISTING) {
        d->last = now;
        ask_list(d, d->have);
    }
}

const mapdl_entry *mapdl_find(const mapdl_t *d, const char *name)
{
    unsigned short i;
    for (i = 0; i < d->have; i++)
        if (!memcmp(d->list[i].name, name, strlen(name) + 1)) return &d->list[i];
    return 0;
}

void mapdl_cache_name(const mapdl_entry *e, char *buf)
{
    static const char hex[] = "0123456789ABCDEF";
    short i;
    memcpy(buf, "MAPS\\", 5);
    for (i = 0; i < 8; i++) buf[5 + i] = hex[(e->crc >> (28 - 4 * i)) & 15];
    memcpy(buf + 13, ".MAP", 5);
}

#ifndef HOST_TEST
int mapdl_save(const mapdl_t *d)
{
    char path[20];
    long fh;
    if (d->state != MD_DONE) return -1;
    Dcreate("MAPS");   /* fails harmlessly when it is there */
    mapdl_cache_name(&d->want, path);
    fh = Fcreate(path, 0);
    if (fh < 0) return -1;
    if (Fwrite((short)fh, (long)d->want.size, d->m->mem) != (long)d->want.size) {
        Fclose((short)fh);
        Fdelete(path);
        return -1;
    }
    Fclose((short)fh);
    return 0;
}
#endif
