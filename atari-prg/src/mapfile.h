/* .MAP files (PROTOCOL.md): v1 is coastline polylines in 10 m units from
 * utils/maps/mkmap.py; v2 has sections (filled land and lake polygons, border
 * lines, named points) in 10 or 100 m units. Both are read in place. */
#ifndef MAPFILE_H
#define MAPFILE_H

enum {
    MAP_OK = 0,
    MAP_ENOENT = -1,     /* cannot open */
    MAP_EMAGIC = -2,     /* not an AMAP file */
    MAP_EVERSION = -3,   /* newer format than we read */
    MAP_ETRUNC = -4,     /* shorter than its own counts say */
    MAP_ENOMEM = -5
};

enum { MS_LAND = 1, MS_LAKE = 2, MS_BORDER = 3, MS_POINTS = 4, MS_COAST = 5, MS_PICTURE = 6 };
/* Section levels: 2 serves every detail view; 3 and 4 split them at
 * MV_NEAR_KM (mapview.h) into farther and nearer */
enum { ML_EVERY = 0, ML_OVERVIEW = 1, ML_DETAIL = 2, ML_MID = 3, ML_NEAR = 4 };
#define MAP_MAX_SECT 16

/* One v2 section: its payload after the u16 count, native shorts */
typedef struct {
    unsigned char kind, level;
    unsigned short count;
    const unsigned char *data;
    unsigned long len;            /* bytes at data */
} map_sect_t;

typedef struct {
    long lat6, lon6;              /* centre, degrees * 1e6 */
    unsigned short range_dam;     /* default view: centre to top, in map units */
    unsigned char version;        /* 1 or 2 */
    unsigned short unit_m;        /* metres per map unit: 10 (v1) or 100 */
    unsigned short nsect;         /* v2 sections */
    map_sect_t sect[MAP_MAX_SECT];
    unsigned short flags;         /* bit0: contains lakes */
    unsigned short count;         /* polylines */
    unsigned long points;         /* total points */
    short minx, miny, maxx, maxy; /* bounding box of all points */
    char name[41];                /* NAME trailer, or "" */
    /* count x { n, n x (x, y) } as native shorts */
    const short *data;
    void *mem;                    /* map_load's Malloc block, for map_free */
    /* v2 while loading (map_open .. map_step): file handle (-1 when all
     * read), size, the next section's offset, bytes read so far, sections
     * left, the screen's resolution */
    long fh;
    unsigned long len, off, pos;
    unsigned short left;
    short rez;
} map_t;

/* Validates buf (len bytes, as read from disk) and fills m. On the 68000
 * the file's big-endian shorts are used in place; elsewhere (host tests)
 * they are byte-swapped in place first. buf must be 2-byte aligned. */
int map_parse(unsigned char *buf, unsigned long len, map_t *m);

/* Does the map's centre match the feed's? Positions on the wire are
 * relative to the feed's centre, so a different centre shifts every
 * aircraft against the coastline. 0.001 degrees (~100 m) of slack. */
int map_matches(const map_t *m, long lat6, long lon6);

/* A map that arrives in pieces (a download from the ESP32): buf holds
 * size bytes (Malloc it: map_free frees it). Each map_mem_add appends n
 * bytes and adds the sections they complete, as map_step does (returns
 * 0, 1 when the map is whole, or a MAP_E error); the name comes last. */
int map_mem_open(map_t *m, unsigned char *buf, unsigned long size, short rez);
int map_mem_add(map_t *m, const unsigned char *data, unsigned long n);

#ifndef HOST_TEST
int map_load(const char *path, map_t *m);   /* Malloc'd until map_free */
/* The same in steps, for a floppy: map_open reads the header and the
 * name; each map_step reads up to max more bytes (keep it a multiple of
 * 1 KB: whole clusters read fastest) and adds the sections it completes (returns 0, 1 when all are in, or a MAP_E error). Pictures
 * for another resolution than rez are skipped (-1 keeps them all). v1
 * maps are read whole by map_open. */
int map_open(const char *path, map_t *m, short rez);
int map_step(map_t *m, long max);
int map_finish(map_t *m);                   /* the rest at once */
void map_free(map_t *m);
#endif

#endif
