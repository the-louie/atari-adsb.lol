/* serial.c under EmuTOS with Hatari's RS-232 wired to files: the 8 KB
 * buffer goes in and comes out again, the port runs at 19200, and a
 * 2011-byte AIRCRAFT frame arrives whole while we deliberately do not read
 * for a second (the stock 256-byte buffer would drop most of it). */
#include "proto.h"
#include "serial.h"
#include "testlib.h"

static long hz200(void) { return *(volatile long *)0x4ba; }
static pparser pp;
static unsigned char tx[PROTO_MAX_FRAME];

typedef struct {
    unsigned char *buf;
    short size;
} iorec_head;

int main(void)
{
    iorec_head *io = Iorec(0);
    unsigned char *old_buf = io->buf;
    short old_size = io->size;
    unsigned char buf[256];
    int got_config = 0, got_status = 0, aircraft = -1;
    long t0;
    pwriter w;
    unsigned short n;

    t_open();
    t_check(serial_open() == 0);
    t_check(io->size == SERIAL_RXBUF && io->buf != old_buf);
    t_check(Rsconf(-2, -1, -1, -1, -1, -1) == 0);   /* 19200 */

    pw_begin(&w, tx, CMD_HELLO);
    n = pw_finish(&w);
    serial_write(tx, n);
    pw_begin(&w, tx, CMD_GETCONFIG);
    n = pw_finish(&w);
    serial_write(tx, n);

    /* Let the whole feed (~2.1 KB, ~1.1 s at 19200) pile up unread. */
    t0 = Supexec(hz200);
    while (Supexec(hz200) - t0 < 300) Vsync();
    t_check(serial_pending() > 1000);
    t_check(!serial_overflowed());

    pp_init(&pp, 100);
    t0 = Supexec(hz200);
    while (Supexec(hz200) - t0 < 400 && !got_status) {
        int i, k = serial_read(buf, sizeof buf);
        for (i = 0; i < k; i++) {
            pp_feed(&pp, buf[i], (unsigned long)Supexec(hz200));
            while (pp_next(&pp)) {
                if (pp_type(&pp) == F_CONFIG) got_config = pp_payload(&pp)[0] == 2;
                if (pp_type(&pp) == F_AIRCRAFT) aircraft = pp_payload(&pp)[0];
                if (pp_type(&pp) == F_STATUS) got_status = 1;
                pp_consume(&pp);
            }
        }
    }
    t_check(got_config);
    t_check(aircraft == 80);
    t_check(got_status);
    t_check(pp.crc_errors == 0);

    serial_close();
    t_check(io->buf == old_buf && io->size == old_size);
    return t_done();
}
