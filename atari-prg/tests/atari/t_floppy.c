/* ADSB.PRG's start with SWEDEN.MAP on drive A: (t_floppy.setup: a .ST
 * image made by tools/mkst.py, Hatari with real floppy timing): the
 * Sweden view is up within 4 s, before the whole map is read, and the
 * rest follows in the background, the other screens' pictures skipped.
 * Times are printed; the whole file read at once is timed too. */
#include "app.h"
#include "mapfile.h"
#include "testlib.h"
#include "tos.h"

static long hz200(void) { return *(volatile long *)0x4ba; }
static long t0, first;
static int done;

static long get_key(app_t *a)
{
    return a->in_offer ? 0x0001001bL : -1;   /* Esc: no ESP32 here */
}

static int on_tick(app_t *a)
{
    long t = Supexec(hz200) - t0;
    if (!first) return 0;
    if (a->map->fh < 0) {
        t_puts("whole map, ticks "); t_dec(t); t_puts("\r\n");
        t_check(a->map->nsect == 12);   /* 14 less the other two screens' pictures */
        done = 1;
        return 1;
    }
    return t > 200L * 60;   /* a minute: give up */
}

static int on_frame(app_t *a)
{
    if (!first) {
        first = Supexec(hz200) - t0;
        t_puts("first frame, ticks "); t_dec(first); t_puts("\r\n");
        t_check(first < 800);   /* 671 ticks, 3.4 s, at 8 MHz */
        t_check(a->map->fh >= 0);   /* still reading */
    }
    return 0;
}

int main(void)
{
    static const app_opts o = {"A:\\SWEDEN.MAP", on_frame, on_tick, get_key, 0, 0, 0};
    map_t m;
    long size, h;
    t_open();
    h = Fopen("A:\\SWEDEN.MAP", FO_READ);
    t_check(h >= 0);
    size = Fseek(0, (short)h, 2);
    Fclose((short)h);
    t0 = Supexec(hz200);
    t_check(map_load("A:\\SWEDEN.MAP", &m) == MAP_OK);
    t_puts("map_load of "); t_dec(size); t_puts(" bytes, ticks "); t_dec(Supexec(hz200) - t0);
    t_puts("\r\n");
    t_check(m.nsect == 14 && m.name[0] == 'S');
    map_free(&m);
    t0 = Supexec(hz200);
    t_check(app_run(&o) == 0);
    t_check(first > 0 && done);
    return t_done();
}
