/* Settings dialog (S): what the ESP32 reports in CONFIG, and the network
 * actions. Key handling and text are pure (host-tested). */
#ifndef SETTINGS_H
#define SETTINGS_H

#include "screen.h"
#include "ui.h"

typedef struct {
    short state;                 /* CONFIG state: 0 no-wifi .. 3 fetch-error */
    long lat6, lon6;
    unsigned short range_dam;
    unsigned char ip[4];
    char ssid[33];
    unsigned short area_km;      /* v2 area radius; 0 from v1 firmware */
    short valid;                 /* a CONFIG has been received */
} esp_config;

enum { SET_NONE, SET_CHANGE, SET_FORGET, SET_CLOSE };

typedef struct {
    ui_buttons buttons;          /* Change network, Forget network, Close */
    short confirm;               /* Forget asked once; Enter again confirms */
    const char *port;            /* where the ESP32 is: "Modem 2", "Modem 1", or 0 */
} settings_t;

/* Fills c from a CONFIG payload; returns 0, or -1 if too short. */
int settings_parse(esp_config *c, const unsigned char *p, unsigned short len);
/* "59.3293 N" / "18.0686 E": 1e-6 degrees to 4 decimals, buf >= 12 */
void settings_deg(char *buf, long v6, int lat);

void settings_open(settings_t *s);
int settings_key(settings_t *s, ui_key k);   /* SET_* */
void settings_draw(const settings_t *s, const esp_config *c, screen_t *scr);

#endif
