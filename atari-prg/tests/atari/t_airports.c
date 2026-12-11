/* The airports in SWEDEN.MAP (utils/maps/mksweden.py, from OurAirports): 38
 * with scheduled service, each named "IATA Name" in the Atari character
 * set, which the M list shows and the markers cut at the space. */
#include "mapfile.h"
#include "rt.h"
#include "testlib.h"

int main(void)
{
    map_t m;
    unsigned short i, k, n = 0, arn = 0, vxo = 0;
    t_open();
    t_check(map_load("C:\\SWEDEN.MAP", &m) == MAP_OK);
    for (i = 0; i < m.nsect; i++) {
        const unsigned char *q = m.sect[i].data;
        if (m.sect[i].kind != MS_POINTS) continue;
        for (k = 0; k < m.sect[i].count; k++, q += 6 + q[1] + (q[1] & 1)) {
            if (q[0] != 1) continue;
            n++;
            t_check(q[1] > 4 && q[6 + 3] == ' ');
            arn += q[1] == 21 && !memcmp(q + 6, "ARN Stockholm-Arlanda", 21);
            /* "VXO Växjö Kronoberg": a and o with umlauts, code page 437 */
            vxo += !memcmp(q + 6, "VXO V\x84xj\x94 Kronoberg", 19);
        }
    }
    t_check(n == 38 && arn == 1 && vxo == 1);
    return t_done();
}
