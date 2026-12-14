/* traffic.c: records decode, positions build trails, absent aircraft
 * expire, and malformed payloads change nothing. */
#include <string.h>

#include "../../src/proj.c"
#include "../../src/traffic.c"
#include "check.h"

static unsigned char buf[3 + 100 * AC_RECORD_SIZE];

static unsigned char *rec(int i, unsigned long icao, const char *cs, short x, short y)
{
    unsigned char *r = buf + 3 + i * AC_RECORD_SIZE;
    memset(r, ' ', AC_RECORD_SIZE);
    r[0] = icao >> 16; r[1] = icao >> 8; r[2] = icao;
    memcpy(r + 3, cs, strlen(cs));
    r[11] = x >> 8; r[12] = x; r[13] = y >> 8; r[14] = y;
    r[15] = 0x05; r[16] = 0xA0;       /* 1440 * 25 ft = 36000 */
    r[17] = 192; r[18] = 113; r[19] = AF_MLAT | AF_DESCEND; r[20] = (unsigned char)-12;
    memcpy(r + 21, "A20N", 4);
    return r;
}

static unsigned short frame(int n, unsigned short age)
{
    buf[0] = n; buf[1] = age >> 8; buf[2] = age;
    return 3 + n * AC_RECORD_SIZE;
}

static traffic_t t;

static aircraft_t *get(unsigned long icao)
{
    int i;
    for (i = 0; i < TRAFFIC_MAX; i++)
        if (t.ac[i].icao == icao) return &t.ac[i];
    return NULL;
}

int main(void)
{
    aircraft_t *a;
    int i;

    traffic_init(&t, 3000);
    rec(0, 0x4ACA12, "SAS1432", -1234, 5678);
    rec(1, 0x000001, "", 0, 0);
    CHECK(traffic_update(&t, buf, frame(2, 7), 100) == 2);
    CHECK(t.count == 2 && t.age == 7 && t.updated == 100);
    a = get(0x4ACA12);
    CHECK(a && strcmp(a->callsign, "SAS1432") == 0 && strcmp(a->type, "A20N") == 0);
    CHECK(a->x == -1234 && a->y == 5678 && a->alt == 1440 && a->track == 192 && a->gs == 113);
    CHECK(a->vrate == -12 && a->flags == (AF_MLAT | AF_DESCEND) && a->trail_n == 0);
    CHECK(get(1) && get(1)->callsign[0] == 0);

    /* It moves: a trail builds, newest first, stamped in seconds */
    for (i = 1; i <= 8; i++) {
        rec(0, 0x4ACA12, "SAS1432", -1234 + i * 10, 5678);
        CHECK(traffic_update(&t, buf, frame(1, 0), 100 + i * 600) == 1);
    }
    a = get(0x4ACA12);
    CHECK(a->x == -1154 && a->trail_n == 8);
    CHECK(TRAIL_X(a, 0) == -1164 && TRAIL_X(a, 7) == -1234);
    CHECK(TRAIL_T(a, 0) == (100 + 7 * 600) / 200 && TRAIL_T(a, 7) == 100 / 200);
    /* Not moving adds nothing */
    CHECK(traffic_update(&t, buf, frame(1, 0), 5000) == 1 && TRAIL_X(a, 0) == -1164 && a->trail_n == 8);
    /* The cap: 60 points */
    for (i = 9; i <= 70; i++) {
        rec(0, 0x4ACA12, "SAS1432", -1234 + i * 10, 5678);
        traffic_update(&t, buf, frame(1, 0), 5000 + i * 200);
    }
    CHECK(a->trail_n == TRAIL_LEN);
    /* Points older than five minutes go at the next expiry pass (entries
     * themselves are kept here: stale_after is raised for this part) */
    t.stale_after = 200L * 1000;
    traffic_expire(&t, 5000 + 70 * 200 + 200 * 100);   /* 100 s after the last move */
    CHECK(a->icao && a->trail_n == TRAIL_LEN);
    traffic_expire(&t, 5000 + 70 * 200 + 200 * 250);   /* 250 s: only points <= 5 min old stay */
    CHECK(a->trail_n > 0 && a->trail_n < TRAIL_LEN);
    {
        unsigned short now_s = (unsigned short)((5000 + 70 * 200 + 200 * 250) / 200);
        CHECK((unsigned short)(now_s - TRAIL_T(a, a->trail_n - 1)) <= TRAIL_SECONDS);
    }
    t.stale_after = 3000;

    /* Everything unseen for 3000 ticks goes */
    traffic_expire(&t, 5000 + 70 * 200 + 3001);
    CHECK(t.count == 0 && !get(1) && !get(0x4ACA12));

    /* Wrong length: refused, nothing changed */
    {
        unsigned long before = t.updated;
        CHECK(traffic_update(&t, buf, frame(1, 0) - 1, 60000) == -1);
        CHECK(traffic_update(&t, buf, 2, 60000) == -1 && t.updated == before);
    }

    /* A full frame of 80 new aircraft fits */
    for (i = 0; i < 80; i++) rec(i, 0x100 + i, "X", (short)i, (short)-i);
    CHECK(traffic_update(&t, buf, frame(80, 0), 70000) == 80 && t.count == 80);
    /* Stamped after the expiry clock was read: fresh, not expired */
    rec(0, 0x777, "LATE", 1, 1);
    CHECK(traffic_update(&t, buf, frame(1, 0), 70100) == 1);
    traffic_expire(&t, 70050);
    CHECK(t.count == 81);
    traffic_expire(&t, 70100 + 3001);
    CHECK(t.count == 0);

    /* v2: two parts of one update, positions as lat/lon, projected */
    {
        static unsigned char q[7 + 2 * AC_RECORD2_SIZE];
        proj_t pr;
        int complete, k;
        aircraft_t *b;
        proj_init(&pr, 59329300L, 18068600L, 10);
        traffic_init(&t, 3000);
        for (k = 0; k < 2; k++) {
            unsigned char *r = q + 7;
            long lat = 59648490L + k * 1000, lon = 17928829L;
            memset(q, 0, sizeof q);
            q[0] = (unsigned char)k; q[1] = 2; q[2] = 0; q[3] = 9; q[4] = 0; q[5] = 4; q[6] = 1;
            memset(r, ' ', AC_RECORD2_SIZE);
            r[0] = 0x4A; r[1] = 0xCA; r[2] = (unsigned char)(0x12 + k);
            memcpy(r + 3, "SAS1432", 7);
            r[11] = (unsigned char)(lat >> 24); r[12] = (unsigned char)(lat >> 16);
            r[13] = (unsigned char)(lat >> 8); r[14] = (unsigned char)lat;
            r[15] = (unsigned char)(lon >> 24); r[16] = (unsigned char)(lon >> 16);
            r[17] = (unsigned char)(lon >> 8); r[18] = (unsigned char)lon;
            r[19] = 0x05; r[20] = 0xA0; r[21] = 192; r[22] = 113; r[23] = AF_MLAT; r[24] = 0;
            memcpy(r + 25, "A20N", 4);
            memcpy(r + 29, "SE-ROH", 6);
            r[37] = 0x04; r[38] = 0xD2;   /* squawk 1234 */
            CHECK(traffic_update2(&t, q, sizeof q - AC_RECORD2_SIZE, 100 + k, &pr, &complete) == 1);
            CHECK(complete == (k == 1) && t.update == 9 && t.age == 4);
        }
        CHECK(t.count == 2 && t.updates == 1);
        b = get(0x4ACA12);
        CHECK(b && b->has_ll && b->lat6 == 59648490L && b->alt == 1440 && strcmp(b->type, "A20N") == 0);
        CHECK(strcmp(b->reg, "SE-ROH") == 0 && b->squawk == 1234);
        {
            short x, y;
            CHECK(proj_point(&pr, 59648490L, 17928829L, &x, &y) && b->x == x && b->y == y);
        }
        CHECK(traffic_update2(&t, q, 6, 200, &pr, &complete) == -1);          /* too short */
        q[0] = 2;
        CHECK(traffic_update2(&t, q, sizeof q - AC_RECORD2_SIZE, 200, &pr, &complete) == -1);  /* part >= parts */
        /* A new map re-projects */
        proj_init(&pr, 62000000L, 16000000L, 100);
        traffic_project(&t, &pr);
        {
            short x, y;
            CHECK(proj_point(&pr, 59648490L, 17928829L, &x, &y) && b->x == x && b->y == y);
        }
    }
    /* Registrations as callsigns: no digits */
    CHECK(ac_is_registration("SEMLT") && ac_is_registration("OYWHL") && ac_is_registration(""));
    CHECK(!ac_is_registration("SAS1432") && !ac_is_registration("RYR49SQ") && !ac_is_registration("HEP01"));
    /* Find (B-119): part of a callsign or registration, any case */
    traffic_init(&t, 3000);
    rec(0, 0x4ACA12, "SAS1432", 0, 0);
    rec(1, 0x4ACA13, "FIN6HA", 10, 10);
    CHECK(traffic_update(&t, buf, frame(2, 0), 100) == 2);
    get(0x4ACA13)->reg[0] = 0;
    memcpy(get(0x4ACA12)->reg, "SE-RJX", 7);
    CHECK(traffic_find(&t, "fin")->icao == 0x4ACA13);
    CHECK(traffic_find(&t, "143")->icao == 0x4ACA12);
    CHECK(traffic_find(&t, "rjx")->icao == 0x4ACA12);   /* the registration */
    CHECK(traffic_find(&t, "SAS14329") == 0 && traffic_find(&t, "") == 0 && traffic_find(&t, "XYZ") == 0);

    return CHECK_DONE();
}
