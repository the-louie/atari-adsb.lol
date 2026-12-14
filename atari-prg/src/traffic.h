/* The aircraft picture, built from AIRCRAFT frames. Pure C (host-tested). */
#ifndef TRAFFIC_H
#define TRAFFIC_H

#include "proj.h"
#include "proto.h"

#define TRAFFIC_MAX 400          /* the ESP32 tracks up to 400 in an area */
#define TRAIL_LEN 64             /* 5 minutes at one point per 6 s update; a power of two */
#define TRAIL_SECONDS 300        /* trail points older than this are dropped */
#define TRAIL_RECENT 60          /* the last minute is drawn brighter */

enum {
    AF_GROUND = 1, AF_EMERGENCY = 2, AF_MLAT = 4, AF_CLIMB = 8, AF_DESCEND = 16, AF_ALT_GEOM = 32
};

/* The k-th newest trail point (0: the newest) */
#define TRAIL_AT(a, k) (((a)->trail_head + (k)) & (TRAIL_LEN - 1))
#define TRAIL_X(a, k) ((a)->trail_x[TRAIL_AT(a, k)])
#define TRAIL_Y(a, k) ((a)->trail_y[TRAIL_AT(a, k)])
#define TRAIL_T(a, k) ((a)->trail_t[TRAIL_AT(a, k)])

typedef struct {
    unsigned long icao;           /* 24-bit address; 0 = free slot */
    char callsign[9];             /* trailing spaces trimmed */
    char type[5];
    char reg[9];                  /* v2: registration, "" if unknown */
    unsigned short squawk;        /* v2: the four digits as decimal; 0xFFFF none */
    short x, y;                   /* map units from the centre (projected) */
    long lat6, lon6;              /* v2: position, degrees * 1e6 */
    unsigned char has_ll;         /* lat6/lon6 valid (v2 records) */
    short alt;                    /* 25 ft units */
    unsigned char track;          /* 360/256 degrees */
    unsigned char gs;             /* 4 kt units */
    unsigned char flags;          /* AF_* */
    signed char vrate;            /* 100 ft/min units */
    unsigned long seen;           /* time of the last frame that had it */
    /* Older positions, a ring: TRAIL_X(a, 0) is the newest, k older ones
     * follow (a move writes one entry instead of shifting them all) */
    short trail_x[TRAIL_LEN], trail_y[TRAIL_LEN];
    unsigned short trail_t[TRAIL_LEN];             /* when, in seconds (clock / 200) */
    unsigned char trail_n, trail_head;
} aircraft_t;

#define TRAFFIC_INDEX 512   /* a power of two above TRAFFIC_MAX */

typedef struct {
    aircraft_t ac[TRAFFIC_MAX];
    short count;                  /* slots in use */
    unsigned short age;           /* the last frame's data age, seconds */
    unsigned long updated;        /* time of the last frame */
    unsigned long stale_after;    /* drop entries unseen this long */
    unsigned short update;        /* v2: update number of the last part */
    unsigned char part, parts;    /* v2: that part (0-based) and the update's part count */
    unsigned long updates;        /* v2: complete updates received */
    /* ICAO -> slot + 1 (0: empty), open addressing: an update of 180
     * aircraft scanned all 400 slots for each */
    short index[TRAFFIC_INDEX];
    short next_free;              /* where to look for a free slot first */
} traffic_t;

void traffic_init(traffic_t *t, unsigned long stale_after);
/* A callsign without digits is a registration (SEMLT, OYWHL): private
 * and general aviation, which route services do not know. Empty too. */
int ac_is_registration(const char *callsign);
/* Applies an AIRCRAFT payload. Returns the number of records, or -1 if
 * the payload's length does not match its count (nothing is changed). */
int traffic_update(traffic_t *t, const unsigned char *p, unsigned short len, unsigned long now);
/* Applies one AIRCRAFT2 part (v2): records carry lat/lon and are
 * projected with p. Returns the record count, or -1 if malformed (nothing
 * changed). *complete is set when this was the update's last part. */
int traffic_update2(traffic_t *t, const unsigned char *p, unsigned short len, unsigned long now,
                    const proj_t *pr, int *complete);
/* The first aircraft (in slot order) whose callsign or registration
 * contains text, letters in any case; NULL for none or empty text. */
const aircraft_t *traffic_find(const traffic_t *t, const char *text);
/* Re-projects every v2 entry, e.g. after the map changed. */
void traffic_project(traffic_t *t, const proj_t *pr);

/* Removes entries not seen for stale_after, and trail points older than
 * TRAIL_SECONDS. */
void traffic_expire(traffic_t *t, unsigned long now);

#endif
