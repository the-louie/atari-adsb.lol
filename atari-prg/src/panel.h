/* The side panel: the left quarter of the screen, always shown, left of
 * the map (80 pixels in ST Low, 160 in Medium and High: whole 16-pixel
 * groups, so the map's pre-drawn pictures stay word-aligned). */
#ifndef PANEL_H
#define PANEL_H

#include "mapview.h"
#include "screen.h"
#include "traffic.h"

short panel_width(const screen_t *s);
/* Its background and the line along its right edge, above the status line */
void panel_draw(screen_t *s, short height);
/* With no aircraft selected: the airspace in the view (v), a little of
 * adsb.lol's list: aircraft in the feed and in view, then rows of flight,
 * type, flight level and speed, highest first, as many as fit and as many
 * columns as the width takes. The small font, over panel_draw's
 * background. tools/sceneref.py draw_airspace mirrors it. */
void panel_airspace(screen_t *s, short height, const traffic_t *t, const mapview_t *v);
/* The selected aircraft instead: callsign, then From and To (its route,
 * when known), hex, type, registration and squawk (v2 feeds), altitude,
 * vertical rate, speed, track, position (v2), distance from the view's
 * centre (unit_m: metres per map unit), seconds since last seen (now: the
 * 200 Hz clock), and EMERGENCY or MLAT. sceneref.draw_details mirrors it. */
void panel_details(screen_t *s, short height, const aircraft_t *a, const mapview_t *v,
                   unsigned short unit_m, unsigned long now, const char *from, const char *to);
/* from, to: the route's IATA codes, or a note ("n/a", "..."); "" shows
 * as "???".
 * An X at the top right closes it: panel_close_box gives its click area. */
void panel_close_box(const screen_t *s, short *x0, short *y0, short *x1, short *y1);

#endif
