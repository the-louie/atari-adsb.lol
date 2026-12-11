/* Maps from the ESP32 (PROTOCOL.md CMD_MAPLIST, CMD_GETMAP): the list of
 * its maps, then one map downloaded a window at a time into a map_t as
 * it arrives (map_mem_add), and saved on the Atari's disk. The protocol
 * logic is pure (host-tested); frames go out through send(). */
#ifndef MAPDL_H
#define MAPDL_H

#include "mapfile.h"

#define MAPDL_MAX 64          /* list entries kept */
#define MAPDL_WINDOW 4096     /* bytes asked for at a time: the receive ring is 8 KB */
#define MAPDL_RETRY 400       /* ticks without MAPDATA before a window is asked again */

typedef struct {
    unsigned short id;
    unsigned long size, crc;
    char name[41];
} mapdl_entry;

enum { MD_IDLE, MD_LISTING, MD_LISTED, MD_LOADING, MD_DONE, MD_FAILED };

typedef struct {
    short state;
    unsigned short total, have;          /* maps in the store, entries received */
    mapdl_entry list[MAPDL_MAX];
    mapdl_entry want;                    /* the map being downloaded */
    unsigned long next, window_end, last;  /* first byte missing, end of the window asked, clock */
    unsigned long retries;
    map_t *m;
    void (*send)(unsigned char type, const unsigned char *p, unsigned short len);
} mapdl_t;

void mapdl_init(mapdl_t *d, void (*send)(unsigned char, const unsigned char *, unsigned short));
void mapdl_list(mapdl_t *d, unsigned long now);   /* asks for the list */
/* Downloads e into m (buf: e->size bytes, Malloc'd; see map_mem_open) */
int mapdl_get(mapdl_t *d, const mapdl_entry *e, map_t *m, unsigned char *buf, short rez, unsigned long now);
/* A MAPLIST or MAPDATA frame (others are ignored): returns 1 when the
 * list is complete or a map section came in, else 0 */
int mapdl_frame(mapdl_t *d, unsigned char type, const unsigned char *p, unsigned short len, unsigned long now);
void mapdl_poll(mapdl_t *d, unsigned long now);   /* asks again after a silence */
/* The list entry named name, or NULL */
const mapdl_entry *mapdl_find(const mapdl_t *d, const char *name);
/* "MAPS\\1A2B3C4D.MAP": where a copy of e is kept (buf: 20 bytes) */
void mapdl_cache_name(const mapdl_entry *e, char *buf);

#ifndef HOST_TEST
/* Writes the downloaded map to its cache name (MAPS\ is made if needed);
 * 0 on success */
int mapdl_save(const mapdl_t *d);
#endif

#endif
