/* map_load under TOS: GEMDOS read, Malloc, and parse of the real file. */
#include "mapfile.h"
#include "testlib.h"

int main(void)
{
    map_t m;
    const short *s;
    unsigned long pts = 0;
    int i;

    t_open();
    t_check(map_load("C:\\NOPE.MAP", &m) == MAP_ENOENT);
    t_check(map_load("C:\\STHLM.MAP", &m) == MAP_OK);
    t_check(m.lat6 == 59329300L && m.lon6 == 18068600L && m.range_dam == 20000);
    t_check(m.count == 121 && m.points == 2768);
    for (s = m.data, i = 0; i < m.count; i++) {
        unsigned short n = (unsigned short)*s++;
        pts += n;
        s += 2 * n;
    }
    t_check(pts == 2768);
    t_check(m.minx < m.maxx && m.miny < m.maxy);
    return t_done();
}
