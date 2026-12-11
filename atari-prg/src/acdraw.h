/* Drawing the traffic over the map: a heading arrow per aircraft, its
 * trail, and an optional callsign / altitude label. */
#ifndef ACDRAW_H
#define ACDRAW_H

#include "mapview.h"
#include "screen.h"
#include "traffic.h"

/* "FL360" at and above 10,000 ft, "3500" below (hundreds), "GND" on the
 * ground. buf needs 6 bytes. */
void ac_alt_label(const aircraft_t *a, char *buf);

/* Draws every aircraft inside the view with its trail (dots: the last
 * minute in the aircraft colour, up to five minutes back in grey; `now` is
 * the 200 Hz clock). dots: a 2x2 dot in the aircraft colour at the head of
 * the trail instead of the arrow (the whole-country view). Returns how
 * many aircraft were drawn. */
/* The selected aircraft's path: its trail when it was selected, then every
 * position since, oldest first, as mv_polyline takes it (n, then pairs);
 * the oldest go when it is full */
#define AC_PATH_MAX 256
typedef struct {
    short n;
    short xy[2 * AC_PATH_MAX];
} ac_path;
void ac_path_start(ac_path *p, const aircraft_t *a);
void ac_path_add(ac_path *p, short x, short y);   /* unless it is the last point */

/* The selected aircraft's airports, in map units (when known and on the
 * map's int16 grid) */
typedef struct {
    short from_ok, from_x, from_y;   /* departure */
    short to_ok, to_x, to_y;         /* destination */
} ac_route;

short ac_draw_all(const traffic_t *t, const mapview_t *v, screen_t *s, int labels, int dots,
                  const aircraft_t *hover, const aircraft_t *sel, const ac_path *path,
                  const ac_route *route, unsigned long now);
/* labels: every aircraft's label; else only hover's (NULL: none). sel,
 * the selected aircraft, is drawn alone: path as a line, its symbol, an
 * 11x11 square around it, a label only if hovered; with a route, a line
 * from the departure airport to the path's start (the aircraft colour)
 * and one on to the destination (C_ROUTE). */

/* The aircraft drawn nearest (x, y) within a 5x5-pixel square centred on
 * its position, or the one whose hover label (as last drawn) is under
 * (x, y), or NULL: the one the mouse hovers over, and the one a click
 * selects */
const aircraft_t *ac_at(const traffic_t *t, const mapview_t *v, short x, short y);
/* Where the hovered aircraft's label went in the last ac_draw_all (its
 * box, border included); 0 if none was drawn */
int ac_hover_box(short *x0, short *y0, short *x1, short *y1);
/* A two-line label (code, then name, from "JKG Jönköping") by the point
 * (px, py) on the map, placed like aircraft labels: an airport's, on
 * hover. Call after ac_draw_all. */
void ac_airport_label(const mapview_t *v, screen_t *s, short px, short py, const char *name);

#endif
