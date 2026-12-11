/* ADSB.PRG: live aircraft over a coastline map, fed by an ESP32 on
 * Modem 1. Keys: + and - zoom, L toggles labels, W opens WiFi setup,
 * S settings, M another location (GEM file selector), Q or Esc quits.
 * With several .MAP files next to it, the file selector opens at start. */
#include "app.h"

int main(void)
{
    static const app_opts opts = {0, 0, 0, 0, 0, 0, 0};
    return app_run(&opts) == 0 ? 0 : 1;
}
