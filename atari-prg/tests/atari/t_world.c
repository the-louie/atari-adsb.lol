/* The map picker (P): esp32sim on Modem 2 serves WORLD.MAP and Norway
 * (t_world.setup builds them with mkpack.py); P shows the world behind
 * the region list, Enter on Europe lists its countries, Enter on Norway
 * downloads it (overview first) and it becomes the map; its copy lands
 * in MAPS\. */
#include "app.h"
#include "dump.h"
#include "rt.h"
#include "testlib.h"
#include "tos.h"

static int step, shown;   /* shown: the region list was drawn and dumped */
static long enter = 0x001C000DL, p_key = 0x00190070L;   /* Return, P */

static long get_key(app_t *a)
{
    if (a->in_offer) return 0x0001001bL;
    if (step == 0 && a->link.state == LK_UP && a->baud == 57600) {   /* the link is up: P */
        step = 1;
        return p_key;
    }
    if (step == 1 && a->in_picker == 1 && shown) {
        t_check(a->picker.count == 1);   /* Europe alone */
        step = 2;
        return enter;
    }
    if (step == 2 && a->in_picker == 2) {
        t_check(a->picker.count == 1);   /* Norway */
        step = 3;
        return enter;
    }
    return -1;
}

static int on_frame(app_t *a)
{
    if (step == 1 && a->in_picker == 1 && !shown) {
        dump_screen("C:\\PICKER.BIN");
        shown = 1;
    }
    if (step != 3 || a->in_picker) return 0;
    if (memcmp(a->status.place, "Europe: Norway", 15)) return 0;   /* the name comes last */
    t_check(a->map->unit_m == 100 && a->map_from == MF_FILE);
    return 1;
}

int main(void)
{
    static const app_opts o = {"C:\\STHLM.MAP", on_frame, 0, get_key, 0, 0, 0};
    static dta_t dta;
    t_open();
    t_check(app_run(&o) == 0);
    t_check(step == 3);
    Fsetdta(&dta);
    t_check(Fsfirst("MAPS\\*.MAP", 0) == 0);   /* WORLD.MAP and Norway kept */
    return t_done();
}
