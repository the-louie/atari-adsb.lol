/* The view onto the map: which decametres land on which pixels. North is
 * up; the centre of the map area is the view centre. */
#ifndef MAPVIEW_H
#define MAPVIEW_H

#include "clip.h"
#include "mapfile.h"
#include "rt.h"
#include "screen.h"

typedef struct {
    short ax, ay, aw, ah;    /* map area on screen, pixels */
    short px, py;            /* pixel of the view centre */
    short cx, cy;            /* view centre, decametres */
    short kx, ky;            /* pixels per decametre, 0.16 fixed point */
    cliprect clip;           /* visible area in decametres */
} mapview_t;

/* range_dam: distance from the centre to the top edge of the area. The
 * horizontal scale follows from the pixel aspect ratio. Ranges shorter
 * than MV_MIN_RANGE(ah) are raised to it, which keeps both scales below
 * one pixel per decametre so mv_x/mv_y are single 16x16 multiplies. */
#define MV_MIN_RANGE(ah) ((unsigned short)(((long)((ah) / 2) << 16) / 16383 + 1))
void mv_init(mapview_t *v, const screen_t *s, short ax, short ay, short aw, short ah,
             short cx, short cy, unsigned short range_dam);

/* Decametres to pixels; valid for points inside v->clip. */
static inline short mv_x(const mapview_t *v, short x)
{
    return (short)(v->px + (short)((muls16((short)(x - v->cx), v->kx) + 0x8000L) >> 16));
}
static inline short mv_y(const mapview_t *v, short y)
{
    return (short)(v->py - (short)((muls16((short)(y - v->cy), v->ky) + 0x8000L) >> 16));
}

/* A point list (n, then n x (x, y) in map units) as connected lines in
 * color, clipped to the view, the map's own rules (tools/mapref.py) */
void mv_polyline(const mapview_t *v, screen_t *s, const short *pts, short color);

/* The map point under pixel (px, py), clamped to int16 */
/* ML_OVERVIEW, ML_MID or ML_NEAR (mapfile.h): the level a view draws at */
short mv_level(const mapview_t *v, const map_t *m);
void mv_unproject(const mapview_t *v, short px, short py, short *x, short *y);
/* The airport whose marker is nearest (px, py), within a 10-pixel square
 * around it: its map position; 0 if there is none */
int mv_airport_at(const mapview_t *v, const map_t *m, short px, short py, short *x, short *y);
/* The same, and its name as stored ("JKG Jönköping"; name holds 32) */
int mv_airport_named(const mapview_t *v, const map_t *m, short px, short py, short *x, short *y, char *name);

/* Draws every polyline in colour; the area must be colour 0 beforehand. */
/* v2: fills land (c1, with c2 where the 4-row pattern `pat` is set, or
 * plain when pat is NULL) and lakes. Draw the outlines with mv_draw_map
 * afterwards. Map area must be pre-cleared or pre-filled with the sea. */
void mv_fill_map(const mapview_t *v, screen_t *s, const map_t *m, short land, short land2,
                 const unsigned short *pat, short lake);

/* How a map layer is coloured (screen.h logical colours, resolved for the
 * current resolution by mv_style) */
typedef struct {
    short sea, land, land2, lake, shore, marker, alert;
    short shores;            /* 0: no shore band, borders set in `border` (zoomed in) */
    short border;
    unsigned short pat[4];   /* land2 where set: speckle (Low), dither (High) */
    short has_pat;
} mapstyle_t;

void mv_style(const screen_t *s, mapstyle_t *st);
/* The whole map layer: sea, then for v2 maps filled land (with its
 * pattern) and lakes, shores and borders, airport markers with their IATA
 * codes and, in detail views, city markers with names; for v1 maps the
 * coastline. Covers the screen s. A map's picture section drawn for this
 * very view (the overview, pre-drawn by utils/maps/mksweden.py) replaces the
 * fill and the outlines. */
void mv_render(const mapview_t *v, screen_t *s, const map_t *m, const mapstyle_t *st);

/* v2 maps switch from their overview to their detail level below this */
#define MV_DETAIL_KM 400
/* ...and within detail views, from their mid (level 3) to their near
 * (level 4) sections below this */
#define MV_NEAR_KM 150
void mv_draw_map(const mapview_t *v, screen_t *s, const map_t *m, short color);

#endif
