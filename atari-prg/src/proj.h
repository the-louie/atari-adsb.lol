/* Latitude/longitude to map units on the Atari, with integers only: the
 * same equirectangular projection as utils/maps/mkmap.py (110574 m per degree
 * of latitude, 111320 * cos(lat0) per degree of longitude), in the map's
 * units: 10 m (v1 maps), 100 m, up to 10 km for the world. No floats: a cosine table and a
 * 32x32->64 bit multiply built from mulu.w. tools/projref.py mirrors it. */
#ifndef PROJ_H
#define PROJ_H

typedef struct {
    long lat0, lon0;          /* centre, degrees * 1e6 */
    unsigned long kx, ky;     /* map units per 1e-6 degree, << 24 */
} proj_t;

/* unit_m: 10 (v1 maps) to 10000 (the world map) */
void proj_init(proj_t *p, long lat0, long lon0, short unit_m);
/* Map units east/north of the centre. Returns 0 (and leaves x, y alone)
 * when the point does not fit int16. */
int proj_point(const proj_t *p, long lat6, long lon6, short *x, short *y);

/* The inverse, for a clicked point: within one map unit of it */
void proj_unpoint(const proj_t *p, short x, short y, long *lat6, long *lon6);

/* cos(lat) * 65536 for lat in degrees * 1e6, linear between whole
 * degrees; exposed for tests */
unsigned long proj_cos(long lat6);
/* round(a * k / 2^s) with a signed, k < 2^31, exact (64-bit internally) */
long proj_mulsh(long a, unsigned long k, short s);

#endif
