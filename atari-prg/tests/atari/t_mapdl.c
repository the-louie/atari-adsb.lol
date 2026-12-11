/* A map from the ESP32 on the 68000: esp32sim on Hatari's Modem 2 serves
 * dist/; the link goes to 57600, the list comes in, SWEDEN.MAP downloads
 * window by window into memory (sections usable as they complete) and is
 * saved as MAPS\<crc>.MAP. Logs how long the overview and the whole map
 * took; the saved copy's CRC-32 must match the list's. */
#include "mapdl.h"
#include "proto.h"
#include "rt.h"
#include "serial.h"
#include "testlib.h"
#include "tos.h"

static long hz200(void) { return *(volatile long *)0x4ba; }
static long now(void) { return Supexec(hz200); }

static pparser pp;
static unsigned char tx[PROTO_MAX_FRAME];
static mapdl_t dl;
static unsigned char got_type[256];

static void send(unsigned char type, const unsigned char *p, unsigned short len)
{
    pwriter w;
    unsigned short i;
    pw_begin(&w, tx, type);
    for (i = 0; i < len; i++) pw_u8(&w, p[i]);
    serial_write(tx, pw_finish(&w));
}

static void pump(void)
{
    unsigned char buf[1024];
    int n = serial_read(buf, sizeof buf), i;
    for (i = 0; i < n; i++) {
        pp_feed(&pp, buf[i], (unsigned long)now());
        while (pp_next(&pp)) {
            got_type[pp_type(&pp)] = 1;
            mapdl_frame(&dl, pp_type(&pp), pp_payload(&pp), pp_len(&pp), (unsigned long)now());
            pp_consume(&pp);
        }
    }
    if (!n) Vsync();
}

static int wait_type(unsigned char t, long ticks)
{
    long t0 = now();
    got_type[t] = 0;
    while (now() - t0 < ticks) {
        pump();
        if (got_type[t]) return 1;
    }
    return 0;
}

static unsigned long crc32(const unsigned char *p, unsigned long n)
{
    unsigned long c = 0xFFFFFFFFUL;
    short k;
    while (n--) {
        c ^= *p++;
        for (k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320UL ^ (c >> 1) : c >> 1;
    }
    return ~c;
}

int main(void)
{
    static map_t m;
    const mapdl_entry *e;
    unsigned char rate[4] = {0, 0, 0xE1, 0x00};   /* 57600 */
    unsigned char *buf;
    long t0, t_over = 0, t_all, fh, len;
    char path[20];

    t_open();
    t_check(serial_open_port(SERIAL_MODEM2) == 0);
    pp_init(&pp, 100);
    send(CMD_HELLO, 0, 0);
    t_check(wait_type(F_CONFIG, 200L * 120));
    send(CMD_SETBAUD, rate, 4);
    t_check(wait_type(F_BAUD, 200L * 120));
    t_check(serial_set_rate(57600) == 0);
    send(CMD_HELLO, 0, 0);
    t_check(wait_type(F_CONFIG, 200L * 120));

    mapdl_init(&dl, send);
    mapdl_list(&dl, (unsigned long)now());
    t0 = now();
    while (dl.state == MD_LISTING && now() - t0 < 200L * 120) {
        pump();
        mapdl_poll(&dl, (unsigned long)now());
    }
    t_check(dl.state == MD_LISTED && dl.have >= 2);
    e = mapdl_find(&dl, "Sweden");
    t_check(e != 0);
    if (!e) return t_done();

    buf = (unsigned char *)Malloc((long)e->size + 1);
    t_check(mapdl_get(&dl, e, &m, buf, 0, (unsigned long)now()) == MAP_OK);
    t0 = now();
    while (dl.state == MD_LOADING && now() - t0 < 200L * 600) {
        pump();
        mapdl_poll(&dl, (unsigned long)now());
        if (!t_over && m.nsect >= 2) t_over = now() - t0;   /* points and this screen's picture */
    }
    t_all = now() - t0;
    t_check(dl.state == MD_DONE && m.nsect == 12);
    t_puts("overview after "); t_dec(t_over); t_puts(" ticks, whole map "); t_dec(t_all);
    t_puts(" ticks, retries "); t_dec((long)dl.retries); t_puts("\r\n");
    t_check(t_over > 0 && t_over < 200L * 15);   /* under 15 s at 57600 */

    t_check(mapdl_save(&dl) == 0);
    mapdl_cache_name(e, path);
    fh = Fopen(path, 0);
    t_check(fh >= 0);
    len = Fseek(0, (short)fh, 2);
    Fclose((short)fh);
    t_check(len == (long)e->size && crc32(buf, e->size) == e->crc);

    serial_set_rate(19200);
    serial_close();
    return t_done();
}
