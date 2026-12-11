/* The application loop against a live esp32sim.py through Hatari's RS-232:
 * after the second AIRCRAFT update the screen is dumped, together with
 * every AIRCRAFT payload applied (RX.BIN) and the status texts, so
 * t_app.check can rebuild the whole picture on the host. */
#include "app.h"
#include "dump.h"
#include "fontdump.h"
#include "rt.h"
#include "testlib.h"

static long rx_fh;

/* RX.BIN: type, u32 clock, u16 length, payload for every traffic frame */
static void on_rx(app_t *a, unsigned char type, const unsigned char *p, unsigned short len,
                  unsigned long t)
{
    unsigned char hdr[7];
    (void)a;
    if (type != F_AIRCRAFT && type != F_AIRCRAFT2) return;
    hdr[0] = type;
    hdr[1] = (unsigned char)(t >> 24); hdr[2] = (unsigned char)(t >> 16);
    hdr[3] = (unsigned char)(t >> 8);  hdr[4] = (unsigned char)t;
    hdr[5] = len >> 8;
    hdr[6] = len;
    Fwrite((short)rx_fh, 7, hdr);
    Fwrite((short)rx_fh, len, p);
}

static int on_frame(app_t *a)
{
    char right[40];
    long fh;
    if (a->updates < 2) return 0;
    status_right(&a->status, right);
    fh = Fcreate("C:\\STATUS.TXT", 0);
    Fwrite((short)fh, strlen(a->status.msg), a->status.msg);
    Fwrite((short)fh, 1, "\n");
    Fwrite((short)fh, strlen(right), right);
    Fclose((short)fh);
    {   /* the clock this frame was drawn for: trail colours depend on it */
        unsigned char b[4];
        b[0] = (unsigned char)(a->drawn_at >> 24); b[1] = (unsigned char)(a->drawn_at >> 16);
        b[2] = (unsigned char)(a->drawn_at >> 8);  b[3] = (unsigned char)a->drawn_at;
        fh = Fcreate("C:\\DRAWN.BIN", 0);
        Fwrite((short)fh, 4, b);
        Fclose((short)fh);
    }
    dump_font();
    t_check(dump_screen("C:\\SCREEN.BIN") == 0);
    t_check(a->status.link == LINK_ONLINE);
    t_puts("frame draw, 5 ms ticks: ");
    t_dec((long)a->frame_ticks);
    t_puts("\r\n");
    /* 28-48 ticks at 8 MHz with ~20 labelled aircraft (46 in ST Low, 48
     * in Medium with the label boxes of B-55; 55 with them as gfx_span rows) (was 44-59 before
     * B-34, 119 at first). Fail on a clear regression. */
    t_check(a->frame_ticks < 50);
    t_check(a->traffic.count > 5);
    {   /* every aircraft that moved between the two updates has a trail */
        short i, trails = 0;
        for (i = 0; i < TRAFFIC_MAX; i++) trails += a->traffic.ac[i].trail_n;
        t_check(trails > 5);
    }
    return 1;
}

int main(void)
{
    static const app_opts o = {"C:\\STHLM.MAP", on_frame, 0, 0, on_rx, 0, 0};
    t_open();
    rx_fh = Fcreate("C:\\RX.BIN", 0);
    t_check(app_run(&o) == 0);
    Fclose((short)rx_fh);
    return t_done();
}
