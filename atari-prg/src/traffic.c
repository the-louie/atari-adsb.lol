#include "traffic.h"

#include "rt.h"

void traffic_init(traffic_t *t, unsigned long stale_after)
{
    memset(t, 0, sizeof *t);
    t->stale_after = stale_after;
}

static void copy_trim(char *dst, const unsigned char *src, short n)
{
    short i;
    for (i = 0; i < n; i++) dst[i] = (char)src[i];
    dst[n] = 0;
    while (n && dst[n - 1] == ' ') dst[--n] = 0;
}

static short hash(unsigned long icao)
{
    return (short)((icao ^ (icao >> 9) ^ (icao >> 18)) & (TRAFFIC_INDEX - 1));
}

/* Every live entry into the index again (after expiry removed some) */
static void reindex(traffic_t *t)
{
    short i, h;
    memset(t->index, 0, sizeof t->index);
    for (i = 0; i < TRAFFIC_MAX; i++)
        if (t->ac[i].icao) {
            for (h = hash(t->ac[i].icao); t->index[h]; h = (h + 1) & (TRAFFIC_INDEX - 1)) {}
            t->index[h] = (short)(i + 1);
        }
}

static aircraft_t *find_or_add(traffic_t *t, unsigned long icao)
{
    short h, i, n;
    for (h = hash(icao); t->index[h]; h = (h + 1) & (TRAFFIC_INDEX - 1))
        if (t->ac[t->index[h] - 1].icao == icao) return &t->ac[t->index[h] - 1];
    /* New: the next free slot from where the last one was found */
    for (n = 0, i = t->next_free; n < TRAFFIC_MAX && t->ac[i].icao; n++)
        i = i + 1 == TRAFFIC_MAX ? 0 : i + 1;
    if (n == TRAFFIC_MAX) return 0;  /* full: the frame's cap makes this rare */
    t->next_free = i + 1 == TRAFFIC_MAX ? 0 : i + 1;
    t->count++;
    memset(&t->ac[i], 0, sizeof t->ac[i]);
    t->ac[i].icao = icao;
    t->index[h] = (short)(i + 1);
    return &t->ac[i];
}

/* A new position: the old one joins the trail, stamped with the time it
 * was seen (seconds, clock / 200). Newest first; the oldest falls off. */
static void moved(aircraft_t *a, short x, short y)
{
    short k;
    if (a->seen && (a->x != x || a->y != y)) {
        k = a->trail_head = (unsigned char)((a->trail_head - 1) & (TRAIL_LEN - 1));
        a->trail_x[k] = a->x;
        a->trail_y[k] = a->y;
        a->trail_t[k] = (unsigned short)(a->seen / 200);
        if (a->trail_n < TRAIL_LEN) a->trail_n++;
    }
    a->x = x;
    a->y = y;
}

int traffic_update(traffic_t *t, const unsigned char *p, unsigned short len, unsigned long now)
{
    short n, i;
    if (len < 3) return -1;
    n = p[0];
    if (len != 3 + n * AC_RECORD_SIZE) return -1;
    t->age = rd16(p + 1);
    t->updated = now;
    for (i = 0, p += 3; i < n; i++, p += AC_RECORD_SIZE) {
        unsigned long icao = (unsigned long)p[0] << 16 | (unsigned long)p[1] << 8 | p[2];
        short x = rd16s(p + 11), y = rd16s(p + 13);
        aircraft_t *a;
        if (!icao) icao = 0x1000000UL;  /* keep 0 meaning "free" */
        a = find_or_add(t, icao);
        if (!a) continue;
        moved(a, x, y);
        copy_trim(a->callsign, p + 3, 8);
        copy_trim(a->type, p + 21, 4);
        a->reg[0] = 0;
        a->squawk = 0xffff;
        a->alt = rd16s(p + 15);
        a->track = p[17];
        a->gs = p[18];
        a->flags = p[19];
        a->vrate = (signed char)p[20];
        a->seen = now;
    }
    return n;
}

/* The fields after the position are the same in both record versions */
static void tail(aircraft_t *a, const unsigned char *p)
{
    a->alt = rd16s(p);
    a->track = p[2];
    a->gs = p[3];
    a->flags = p[4];
    a->vrate = (signed char)p[5];
}

int traffic_update2(traffic_t *t, const unsigned char *p, unsigned short len, unsigned long now,
                    const proj_t *pr, int *complete)
{
    short n, i;
    *complete = 0;
    if (len < 7) return -1;
    n = p[6];
    if (len != 7 + n * AC_RECORD2_SIZE || p[0] >= p[1]) return -1;
    t->age = rd16(p + 4);
    t->update = rd16(p + 2);
    t->part = p[0];
    t->parts = p[1];
    t->updated = now;
    if (p[0] == p[1] - 1) {
        *complete = 1;
        t->updates++;
    }
    for (i = 0, p += 7; i < n; i++, p += AC_RECORD2_SIZE) {
        unsigned long icao = (unsigned long)p[0] << 16 | (unsigned long)p[1] << 8 | p[2];
        long lat = rd32s(p + 11), lon = rd32s(p + 15);
        short x, y;
        aircraft_t *a;
        if (!icao) icao = 0x1000000UL;
        a = find_or_add(t, icao);
        if (!a) continue;
        /* Off the map's int16 range: keep it, parked at the edge */
        if (!proj_point(pr, lat, lon, &x, &y)) {
            x = 32767;
            y = 32767;
        }
        moved(a, x, y);
        a->lat6 = lat;
        a->lon6 = lon;
        a->has_ll = 1;
        copy_trim(a->callsign, p + 3, 8);
        copy_trim(a->type, p + 25, 4);
        copy_trim(a->reg, p + 29, 8);
        a->squawk = rd16(p + 37);
        tail(a, p + 19);
        a->seen = now;
    }
    return n;
}

void traffic_project(traffic_t *t, const proj_t *pr)
{
    short i;
    for (i = 0; i < TRAFFIC_MAX; i++) {
        aircraft_t *a = &t->ac[i];
        if (!a->icao || !a->has_ll) continue;
        if (!proj_point(pr, a->lat6, a->lon6, &a->x, &a->y)) a->x = a->y = 32767;
        a->trail_n = 0;   /* old trail points were in the old map's units */
    }
}

void traffic_expire(traffic_t *t, unsigned long now)
{
    short i, gone;
    unsigned short sec = (unsigned short)(now / 200);
    for (i = 0; i < TRAFFIC_MAX; i++) {
        aircraft_t *a = &t->ac[i];
        while (a->trail_n && (unsigned short)(sec - TRAIL_T(a, a->trail_n - 1)) > TRAIL_SECONDS)
            a->trail_n--;
    }
    for (i = 0, gone = 0; i < TRAFFIC_MAX; i++)
        /* Signed: an entry stamped after `now` (a caller's clock read
         * before the update) is fresh, not 4 billion ticks old. */
        if (t->ac[i].icao && (long)(now - t->ac[i].seen) > (long)t->stale_after) {
            t->ac[i].icao = 0;
            t->count--;
            gone = 1;
        }
    if (gone) reindex(t);
}

int ac_is_registration(const char *callsign)
{
    const char *c = callsign;
    if (!*c) return 1;
    for (; *c; c++)
        if (*c >= '0' && *c <= '9') return 0;
    return 1;
}

static char upper(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }

/* Does s contain text, letters in any case? */
static int contains(const char *s, const char *text)
{
    for (; *s; s++) {
        const char *a = s, *b = text;
        while (*a && *b && upper(*a) == upper(*b)) a++, b++;
        if (!*b) return 1;
    }
    return 0;
}

const aircraft_t *traffic_find(const traffic_t *t, const char *text)
{
    short i;
    if (!text[0]) return 0;
    for (i = 0; i < TRAFFIC_MAX; i++) {
        const aircraft_t *a = &t->ac[i];
        if (a->icao && (contains(a->callsign, text) || contains(a->reg, text))) return a;
    }
    return 0;
}
