/* proj.c on the 68000: a grid of points around Stockholm (10 m units) and
 * over all of Sweden (100 m units), written to PROJ.BIN for t_proj.check,
 * which recomputes them with tools/projref.py and needs exact equality. */
#include "proj.h"
#include "testlib.h"

static unsigned char buf[4096];

static void put32(unsigned char *p, long v)
{
    p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v;
}

int main(void)
{
    proj_t p;
    long lat, lon, h;
    short x, y, pass;
    unsigned short n = 0;

    t_open();
    for (pass = 0; pass < 2; pass++) {
        if (pass == 0) proj_init(&p, 59329300L, 18068600L, 10);
        else proj_init(&p, 62000000L, 16000000L, 100);
        put32(buf + n, (long)p.kx);
        put32(buf + n + 4, (long)p.ky);
        n += 8;
        for (lat = pass ? 54000000L : 57000000L; lat <= (pass ? 70000000L : 61500000L); lat += pass ? 1234567L : 456789L)
            for (lon = pass ? 3000000L : 13000000L; lon <= (pass ? 32000000L : 23000000L); lon += pass ? 2345678L : 876543L) {
                int ok = proj_point(&p, lat, lon, &x, &y);
                buf[n++] = (unsigned char)ok;
                buf[n++] = (unsigned char)(x >> 8); buf[n++] = (unsigned char)x;
                buf[n++] = (unsigned char)(y >> 8); buf[n++] = (unsigned char)y;
            }
    }
    h = Fcreate("C:\\PROJ.BIN", 0);
    t_check(Fwrite((short)h, n, buf) == n);
    Fclose((short)h);
    return t_done();
}
