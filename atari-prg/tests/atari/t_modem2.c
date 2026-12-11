/* The link on Modem 2 (the SCC's channel B) under Hatari: serial.c +
 * proto.c talking to esp32sim.py through --scc-b-in/out, at 19200, then
 * at RATE after CMD_SETBAUD with sccrx.S receiving: every frame intact.
 * RAW.BIN keeps what arrived at RATE, to compare with Hatari's --trace scc. */
#include "proto.h"
#include "rt.h"
#include "serial.h"
#include "testlib.h"

static long hz200(void) { return *(volatile long *)0x4ba; }
static long now(void) { return Supexec(hz200); }
#ifndef RATE
#define RATE 57600UL
#endif
static pparser pp;
static unsigned char raw[16000];
static long nraw, capture;
static unsigned char tx[PROTO_MAX_FRAME];
static unsigned char seen[256];
static unsigned char config[16];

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
        if (capture) for (i = 0; i < n && nraw < (long)sizeof raw; i++) raw[nraw++] = buf[i];
        for (i = 0; i < n; i++) {
            pp_feed(&pp, buf[i], (unsigned long)now());
            while (pp_next(&pp)) {
                unsigned char t = pp_type(&pp);
                if (t == F_CONFIG) memcpy(config, pp_payload(&pp), sizeof config);
                seen[t]++;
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
    t_open();
    t_check(serial_open_port(SERIAL_MODEM2) == 0);
    t_check(Bconmap(-1) == SERIAL_MODEM2);
    pp_init(&pp, 100);

    send0(CMD_HELLO);
    t_check(wait_for(F_CONFIG, 200L * 120));
    t_check(config[0] == 2 && rd32s(config + 1) == 59329300L);   /* online, Stockholm */
    t_check(wait_for(F_AIRCRAFT, 200L * 120));                   /* traffic flows */
    t_check(wait_for(F_AIRCRAFT, 200L * 120));
    t_check(pp.crc_errors <= 1 && !serial_overflowed());          /* joining mid-frame may cost one */

    {   /* CMD_SETBAUD: 115200, and traffic still parses */
        pwriter w;
        unsigned long skipped, crc;
        pw_begin(&w, tx, CMD_SETBAUD);
        pw_u32(&w, RATE);
        serial_write(tx, pw_finish(&w));
        t_check(wait_for(F_BAUD, 200L * 120));
        t_check(serial_set_rate(RATE) == 0);
        capture = 1;
        send0(CMD_HELLO);
        t_check(wait_for(F_CONFIG, 200L * 120));
        skipped = pp.skipped;
        crc = pp.crc_errors;
        t_check(wait_for(F_AIRCRAFT, 200L * 120));
        t_check(wait_for(F_AIRCRAFT, 200L * 120));
        t_check(wait_for(F_AIRCRAFT, 200L * 120));
        t_puts("at "); t_dec(RATE); t_puts(": skipped "); t_dec((long)(pp.skipped - skipped));
        t_puts(" crc "); t_dec((long)(pp.crc_errors - crc));
        t_puts("\r\n");
        t_check(pp.skipped == skipped && pp.crc_errors == crc && !serial_overflowed());
        t_check(serial_set_rate(19200) == 0);
        {
            long fh = Fcreate("C:\\RAW.BIN", 0);
            Fwrite((short)fh, nraw, raw);
            Fclose((short)fh);
        }
    }
    serial_close();
    t_check(Bconmap(-1) == SERIAL_MODEM1);                        /* put back */
    return t_done();
}
