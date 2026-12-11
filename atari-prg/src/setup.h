/* WiFi setup driven from the Atari (the ESP32 has no screen):
 *
 *   SCANNING --SCAN_RESULT--> LIST --Enter--> PASSWORD --Enter--> CONNECTING
 *      ^                        |  (open network skips PASSWORD)     |
 *      +---------- R -----------+                                 WIFI_RESULT
 *                               ^                                    v
 *                               +------ any key (failure) ------ RESULT
 *   RESULT (success) --any key--> done, back to the map. Esc leaves.
 *
 * The state machine (setup.c) is pure logic with frames sent through a
 * callback and the clock passed in; setup_draw.c draws it. */
#ifndef SETUP_H
#define SETUP_H

#include "screen.h"
#include "ui.h"

#define SETUP_MAX_NETS 32
#define SETUP_SCAN_TIMEOUT (200L * 15)
#define SETUP_CONNECT_TIMEOUT (200L * 40)

enum { SU_SCANNING, SU_LIST, SU_PASSWORD, SU_CONNECTING, SU_RESULT, SU_DONE, SU_CANCELLED };

typedef struct {
    char ssid[33];
    signed char rssi;
    unsigned char flags;   /* bit0 encrypted, bit1 unsupported (WPA3-only) */
    char right[10];        /* "-48", "-66 WPA3", "-80 open" */
} setup_net;

typedef struct {
    short state;
    setup_net nets[SETUP_MAX_NETS];
    const char *names[SETUP_MAX_NETS], *rights[SETUP_MAX_NETS];
    ui_list list;
    ui_field pass;
    short chosen;                 /* index into nets */
    short ok;                     /* RESULT: 1 success, 0 failure */
    char message[70];             /* RESULT / error text */
    unsigned long deadline;
    short step;                   /* busy spinner */
    /* Sends a frame of `type` with the payload; set by the owner */
    void (*send)(unsigned char type, const unsigned char *p, unsigned short len);
} setup_t;

void setup_begin(setup_t *s, unsigned long now);
void setup_on_frame(setup_t *s, unsigned char type, const unsigned char *p, unsigned short len,
                    unsigned long now);
void setup_key(setup_t *s, ui_key k, unsigned long now);
void setup_tick(setup_t *s, unsigned long now);
void setup_draw(const setup_t *s, screen_t *scr);

#endif
