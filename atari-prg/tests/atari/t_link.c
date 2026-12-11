/* The whole link under Hatari: serial.c + proto.c on the Atari talking to
 * utils/sim/esp32sim.py through Hatari's RS-232. Emulated time runs several
 * times faster than the simulator's wall clock, so waits are generous. */
#include "proto.h"
#include "rt.h"
#include "serial.h"
#include "testlib.h"

static long hz200(void) { return *(volatile long *)0x4ba; }
static long now(void) { return Supexec(hz200); }

static pparser pp;
static unsigned char tx[PROTO_MAX_FRAME];
static unsigned char last[256][64];   /* first 64 payload bytes per type */
static unsigned short last_len[256];
static unsigned char seen[256];

static void send0(unsigned char type)
{
    pwriter w;
    pw_begin(&w, tx, type);
    serial_write(tx, pw_finish(&w));
}

/* Pump the link until a frame of `type` arrives; 0 on timeout. */
static int wait_for(unsigned char type, long ticks)
{
    unsigned char buf[256];
    long t0 = now();
    seen[type] = 0;
    while (now() - t0 < ticks) {
        int i, n = serial_read(buf, sizeof buf);
        for (i = 0; i < n; i++) {
            pp_feed(&pp, buf[i], (unsigned long)now());
            while (pp_next(&pp)) {
                unsigned char t = pp_type(&pp);
                unsigned short len = pp_len(&pp);
                memcpy(last[t], pp_payload(&pp), len < 64 ? len : 64);
                last_len[t] = len;
                seen[t] = 1;
                pp_consume(&pp);
            }
        }
        if (seen[type]) return 1;
        if (!n) Vsync();
    }
    return 0;
}

int main(void)
{
    pwriter w;
    unsigned long crc_before;

    t_open();
    t_check(serial_open() == 0);
    pp_init(&pp, 100);

    send0(CMD_HELLO);
    t_check(wait_for(F_CONFIG, 200L * 120));
    t_check(last[F_CONFIG][0] == 2);                        /* online */
    t_check(rd32s(last[F_CONFIG] + 1) == 59329300L);

    t_check(wait_for(F_AIRCRAFT, 200L * 120));
    t_check(last[F_AIRCRAFT][0] > 5);
    t_check(last_len[F_AIRCRAFT] == 3 + last[F_AIRCRAFT][0] * AC_RECORD_SIZE);
    crc_before = pp.crc_errors;   /* joining mid-stream may cost one frame */

    pw_begin(&w, tx, CMD_SETCENTER);
    pw_u32(&w, 57708870UL);       /* Gothenburg */
    pw_u32(&w, 11974560UL);
    pw_u16(&w, 15000);
    serial_write(tx, pw_finish(&w));
    t_check(wait_for(F_CONFIG, 200L * 120));
    t_check(rd32s(last[F_CONFIG] + 1) == 57708870L);
    t_check(rd16(last[F_CONFIG] + 9) == 15000);

    send0(CMD_SCAN);
    t_check(wait_for(F_SCAN_RESULT, 200L * 120));
    t_check(last[F_SCAN_RESULT][0] == 5);
    t_check(last[F_SCAN_RESULT][3] == 5 && memcmp(last[F_SCAN_RESULT] + 4, "Hemma", 5) == 0);

    t_check(wait_for(F_AIRCRAFT, 200L * 120));
    t_check(pp.crc_errors == crc_before);
    t_check(!serial_overflowed());

    serial_close();
    return t_done();
}
