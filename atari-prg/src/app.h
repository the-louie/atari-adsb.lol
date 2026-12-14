/* The application: map, live traffic from the ESP32 link, status line and
 * keys. main.c runs it; test programs run it with hooks. */
#ifndef APP_H
#define APP_H

#define ADSB_VERSION "0.17"   /* shown at start with the protocol version */

#include "demo.h"
#include "link.h"
#include "mapview.h"
#include "mouse.h"
#include "proto.h"
#include "settings.h"
#include "setup.h"
#include "status.h"
#include "traffic.h"

typedef struct app app_t;

enum { MF_FILE, MF_DOWNLOAD, MF_CACHE };   /* app_t.map_from */

typedef struct {
    const char *map;   /* .MAP to load; NULL = the first *.MAP found */
    /* Called after each screen update; return nonzero to quit. */
    int (*on_frame)(app_t *a);
    /* Called once per pass of the loop; return nonzero to quit. */
    int (*on_tick)(app_t *a);
    /* Returns the next key as Bconin would, or -1 for none. NULL = the
     * keyboard. Tests script keys through this. */
    long (*get_key)(app_t *a);
    /* Called with every valid frame received, before it is applied. */
    void (*on_rx)(app_t *a, unsigned char type, const unsigned char *p, unsigned short len,
                  unsigned long t);
    /* Fills in the mouse as mouse_read would. NULL = the mouse. */
    void (*get_mouse)(app_t *a, mouse_t *m);
    /* Called when a new view has been announced on screen (outline,
     * "Drawing map...") and is about to be drawn. For tests. */
    void (*on_busy)(app_t *a);
} app_opts;

struct app {
    traffic_t traffic;
    status_t status;
    link_t link;
    setup_t setup;
    int in_setup;              /* the WiFi dialog is open */
    int setup_declined;        /* Esc: do not reopen it by itself */
    esp_config config;         /* the ESP32's last CONFIG */
    settings_t settings;
    int in_settings;           /* the settings dialog is open */
    int in_offer;              /* "no ESP32, demo mode?" is showing */
    int in_picker;             /* P: 1 the region list, 2 a region's countries */
    ui_list picker;            /* ...its entries */
    int in_places;             /* M: the airport list is showing */
    int in_help;               /* Help: the key list and colour legend are showing */
    int in_diag;               /* D: the link's counters are showing */
    int in_find;               /* /: the find box is open; 2 after a search found nothing */
    ui_field find;             /* ...its text */
    int follow;                /* F: the view keeps the selected aircraft in sight */
    unsigned long follow_moves;   /* ...re-centrings made for it (t_follow) */
    unsigned long frames;      /* valid frames received, of any type */
    const pparser *rx;         /* the receiver: its crc_errors and skipped */
    ui_list places;            /* ...its entries: place_names[] */
    const char *const *place_names;
    int offered;               /* ...and has been shown once */
    ui_buttons offer;          /* Demo, Keep waiting */
    int centre_sent;           /* v1: the map's centre went to the ESP32 */
    int area_sent;             /* v2: CMD_SETAREA for the view went out */
    int v2;                    /* the feed speaks AIRCRAFT2 */
    int demo;                  /* demo traffic instead of the ESP32 */
    demo_t demo_state;
    unsigned long updates;     /* AIRCRAFT frames applied */
    unsigned long foreign_frames;   /* frames in another protocol version */
    unsigned long bad_frames;       /* traffic frames that did not decode */
    unsigned short range_dam;  /* current zoom: centre to top, in map units */
    short cx, cy;              /* view centre, map units (0, 0: the map's centre) */
    const mapview_t *view;     /* the view drawn */
    const map_t *map;          /* the map (map->fh >= 0 while still loading) */
    long area_lat6, area_lon6; /* the last CMD_SETAREA sent */
    unsigned short area_km;
    short busy_x0, busy_y0, busy_x1, busy_y1;   /* the last outline drawn (x1 < x0: none) */
    int labels;                /* L: every label; else only the hovered one */
    const aircraft_t *hover;   /* the aircraft under the mouse, or NULL */
    char hover_port[32];       /* ...else the airport under it ("JKG Jönköping"), or "" */
    unsigned long selected;    /* ICAO of the aircraft clicked, 0: none */
    short port;                /* SERIAL_MODEM2 or SERIAL_MODEM1: where the ESP32 is looked for */
    long baud;                 /* the link rate (CMD_SETBAUD): 19200, or 57600 on Modem 2 */
    short baud_state;          /* BD_*: the switch to 115200 */
    unsigned long baud_due;    /* ... and when its current step times out */
    unsigned long last_rx;     /* when the last valid frame arrived */
    short map_from;            /* MF_*: where the map came from */
    char filter[5];            /* CMD_FILTER: the airport whose traffic alone is shown, "" all */
    /* Its route (CMD_ROUTE/ROUTE): 0 not asked, 1 asked, 2 answered;
     * IATA codes, "" when unknown */
    short route_state;
    char route_from[5], route_to[5];
    unsigned long frame_ticks; /* time to draw the last frame, 5 ms units */
    /* Profile counters, 5 ms units (t_speed reads them): the last traffic
     * batch read and applied, map layer drawn, panel redrawn, loop pass */
    unsigned long prof_rx, prof_layer, prof_panel, prof_pass;
    unsigned long drawn_at;    /* the clock value the last frame was drawn for */
    const app_opts *opts;
};

/* Returns 0 on a normal quit, or a negative error before the display
 * opened: -1 screen, -2 no map, -3 serial. The message is printed. */
int app_run(const app_opts *o);

/* Sends one frame to the ESP32 (for tests and dialogs). */
void app_send(unsigned char type, const unsigned char *p, unsigned short len);


#endif
