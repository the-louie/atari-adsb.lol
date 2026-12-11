/* Zoom steps, as distance from the view's centre to its top: 25, 50, 100,
 * 200, 320, 500, 800 km. Pure (host-tested). */
#ifndef ZOOM_H
#define ZOOM_H

/* The range one step in (dir < 0) or out (dir > 0) from `range` (map
 * units), for a map of unit_m metres per unit. Only steps that fit int16
 * units are offered; a range between steps goes to the neighbouring step.
 * Returns `range` itself when there is no step that way. */
unsigned short zoom_step(unsigned short range, unsigned short unit_m, int dir);

/* How far in a view is, for the status line: 0 for the whole map
 * (range >= map_range), then one per zoom step below it; *levels gets the
 * number of those steps (SWEDEN.MAP: 500 ... 25 km, 6). */
short zoom_level(unsigned short range, unsigned short map_range, unsigned short unit_m, short *levels);

#endif
