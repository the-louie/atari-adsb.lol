/* No .MAP next to the program: ADSB.PRG finds esp32sim on Modem 2, lists
 * its maps (t_remote.setup serves SWEDEN.MAP alone), downloads the map,
 * shows the overview while the rest streams in, and keeps a copy in
 * MAPS\; a second start takes the copy instead of downloading. */
#include "app.h"
#include "rt.h"
#include "testlib.h"
#include "tos.h"

static int run;

static int on_frame(app_t *a)
{
    if (run == 1) {
        if (memcmp(a->status.msg, "Map kept in MAPS\\", 17)) return 0;   /* the whole map, saved */
        t_check(a->map_from == MF_DOWNLOAD && !memcmp(a->status.place, "Sweden", 7));
        t_check(a->map->nsect == 12);
        return 1;
    }
    t_check(a->map_from == MF_CACHE && !memcmp(a->status.place, "Sweden", 7));
    return 1;
}

int main(void)
{
    static const app_opts o = {0, on_frame, 0, 0, 0, 0, 0};
    static dta_t dta;
    t_open();
    run = 1;
    t_check(app_run(&o) == 0);
    Fsetdta(&dta);
    t_check(Fsfirst("MAPS\\*.MAP", 0) == 0 && dta.length > 300000L);
    run = 2;
    t_check(app_run(&o) == 0);
    return t_done();
}
