#include "serial.h"

#include "rt.h"
#include "tos.h"

/* XBIOS Iorec layout (TOS 1.x/2.x) */
typedef struct {
    unsigned char *buf;
    short size;
    volatile short head;  /* index of the last byte read */
    volatile short tail;  /* index of the last byte written by the MFP IRQ */
    short low, high;      /* flow control water marks */
} iorec_t;

/* MFP 68901 USART registers */
#define MFP_RSR (*(volatile unsigned char *)0xfffa2bL)  /* receiver status */
#define MFP_UDR (*(volatile unsigned char *)0xfffa2fL)  /* data */
#define RSR_ENABLE 0x01

#define RS_19200 0
#define UCR_8N1 0x88       /* clock /16, 8 data bits, 1 stop bit, no parity */

static unsigned char rxbuf[SERIAL_RXBUF];
static iorec_t *rx;
static iorec_t saved;
static long saved_speed, saved_fmt, saved_map = -1;
static int is_open, is_port;
static long serial_rate = 19200;
static volatile int overflowed;

/* sccrx.S: Modem 2's receive interrupt, into the Iorec at scc_iorec,
 * hooked both as the SCC's own vector and on the level 5 autovector */
void scc_rx_isr(void);
void scc_auto5_isr(void);
extern iorec_t *scc_iorec;
extern void (*scc_auto5_old)(void);
#define SCC_RX_VECTOR (*(void (**)(void))0x190L)
#define AUTO5_VECTOR (*(void (**)(void))0x74L)
static void (*saved_scc_rx)(void);

static long hook_scc_rx(void)
{
    short sr;
    __asm__ volatile("move.w %%sr,%0\n\tori.w #0x0700,%%sr" : "=d"(sr));
    saved_scc_rx = SCC_RX_VECTOR;
    SCC_RX_VECTOR = scc_rx_isr;
    scc_auto5_old = AUTO5_VECTOR;
    AUTO5_VECTOR = scc_auto5_isr;
    __asm__ volatile("move.w %0,%%sr" : : "d"(sr));
    return 0;
}

static long unhook_scc_rx(void)
{
    SCC_RX_VECTOR = saved_scc_rx;
    AUTO5_VECTOR = scc_auto5_old;
    return 0;
}

/* Swapping the buffer must not race the receive interrupt, so it runs in
 * supervisor mode with the interrupt mask raised. */
static iorec_t *swap_to;
static long swap_buffer(void)
{
    short sr;
    __asm__ volatile("move.w %%sr,%0\n\tori.w #0x0700,%%sr" : "=d"(sr));
    rx->buf = swap_to->buf;
    rx->size = swap_to->size;
    rx->head = swap_to->head;
    rx->tail = swap_to->tail;
    rx->low = swap_to->low;
    rx->high = swap_to->high;
    __asm__ volatile("move.w %0,%%sr" : : "d"(sr));
    return 0;
}

/* If the ESP32 was already sending while TOS booted, the USART overran
 * before any handler ran, and an overrun left pending stops reception for
 * good. Reading the status and then the data register clears it; turning
 * the receiver off and on again resets it. */
static long reset_receiver(void)
{
    volatile unsigned char junk;
    MFP_RSR = 0;
    junk = MFP_RSR;
    junk = MFP_UDR;
    (void)junk;
    MFP_RSR = RSR_ENABLE;
    return 0;
}

int serial_open(void) { return serial_open_port(SERIAL_MODEM1); }

int serial_open_port(int port)
{
    static iorec_t mine;
    long map;

    if (is_open) return port == is_port ? 0 : -1;

    /* TOS 2.x routes AUX through Bconmap; point it at the port. On a TOS
     * without Bconmap the call returns its own opcode (44): Modem 1 only. */
    map = Bconmap(-1);
    if (map == 44) {
        if (port != SERIAL_MODEM1) return -1;
    } else if (map != port) {
        if (Bconmap(port) == 0) return -1;   /* no such device */
        if (saved_map < 0) saved_map = map;
    }

    rx = Iorec(0);
    saved = *rx;
    saved_speed = Rsconf(-2, -1, -1, -1, -1, -1);
    saved_fmt = Rsconf(-1, -1, -1, -1, -1, -1);  /* ucr<<24 | rsr<<16 | tsr<<8 | scr */

    mine.buf = rxbuf;
    mine.size = SERIAL_RXBUF;
    mine.head = mine.tail = 0;
    mine.low = SERIAL_RXBUF / 4;
    mine.high = SERIAL_RXBUF * 3 / 4;
    swap_to = &mine;
    Supexec(swap_buffer);

    Rsconf(RS_19200, 0, UCR_8N1, -1, -1, -1);
    if (port == SERIAL_MODEM1) Supexec(reset_receiver);   /* the MFP's */
    else {   /* the SCC: our own receive interrupt, fast enough for 115200 */
        scc_iorec = rx;
        Supexec(hook_scc_rx);
    }
    overflowed = 0;
    is_open = 1;
    is_port = port;
    serial_rate = 19200;
    return 0;
}

void serial_close(void)
{
    if (!is_open) return;
    if (is_port == SERIAL_MODEM2) {
        if (serial_rate != 19200) serial_set_rate(19200);
        Supexec(unhook_scc_rx);
    }
    Rsconf((short)saved_speed, -1, (short)((unsigned long)saved_fmt >> 24), -1, -1, -1);
    saved.head = saved.tail = 0;
    swap_to = &saved;
    Supexec(swap_buffer);
    if (saved_map >= 0) Bconmap(saved_map);
    saved_map = -1;
    is_open = 0;
}

int serial_pending(void)
{
    int n = rx->tail - rx->head;
    return n < 0 ? n + rx->size : n;
}

int serial_overflowed(void)
{
    int o = overflowed;
    overflowed = 0;
    return o;
}

int serial_read(unsigned char *buf, int max)
{
    int n = 0;
    short head = rx->head;
    short tail = rx->tail;

    /* The ring holds size-1 bytes; one short of that means the IRQ has
     * been dropping input. */
    int pending = tail - head;
    if (pending < 0) pending += rx->size;
    if (pending >= rx->size - 1) overflowed = 1;

    while (head != tail && n < max) {   /* contiguous spans of the ring */
        short from = head + 1 >= rx->size ? 0 : head + 1;
        short end = tail >= from ? tail : rx->size - 1;
        short k = end - from + 1;
        if (k > max - n) k = (short)(max - n);
        memcpy(buf + n, rxbuf + from, (unsigned long)k);
        n += k;
        head = (short)(from + k - 1);
    }
    rx->head = head;  /* one word write: atomic against the IRQ */
    return n;
}

/* Z85C30 channel B on the Mega STE: write register n = write n to the
 * control port, then the value */
#define SCC_CB (*(volatile unsigned char *)0xffff8c85L)

static void scc_wr(unsigned char r, unsigned char v)
{
    SCC_CB = r;
    SCC_CB = v;
}

static unsigned char scc_clock_mode;   /* WR4: 0x84 x32 (115200), 0xc4 x64 (57600) */

static long scc_rtxc(void)
{
    short sr;
    __asm__ volatile("move.w %%sr,%0\n\tori.w #0x0700,%%sr" : "=d"(sr));
    scc_wr(4, scc_clock_mode);   /* x32 or x64 clock, 1 stop bit, no parity */
    scc_wr(11, 0x00);   /* receive and transmit clocks from RTxC (3.672 MHz) */
    scc_wr(14, 0x00);   /* baud rate generator off */
    __asm__ volatile("move.w %0,%%sr" : : "d"(sr));
    return 0;
}

/* Back to TOS's clocking (the baud rate generator from PCLK), which its
 * Rsconf takes for granted and does not set again */
static long scc_brg(void)
{
    short sr;
    __asm__ volatile("move.w %%sr,%0\n\tori.w #0x0700,%%sr" : "=d"(sr));
    scc_wr(11, 0x50);   /* receive and transmit clocks from the BRG */
    scc_wr(14, 0x03);   /* BRG from PCLK, enabled */
    __asm__ volatile("move.w %0,%%sr" : : "d"(sr));
    return 0;
}

int serial_set_rate(long baud)
{
    if (!is_open) return -1;
    if (baud == 19200) {
        if (is_port == SERIAL_MODEM2) Supexec(scc_brg);
        Rsconf(RS_19200, 0, UCR_8N1, -1, -1, -1);   /* TOS's own setup, either port */
        serial_rate = 19200;
        return 0;
    }
    if ((baud != 115200 && baud != 57600) || is_port != SERIAL_MODEM2) return -1;
    scc_clock_mode = baud == 115200 ? 0x84 : 0xc4;
    Supexec(scc_rtxc);
    serial_rate = baud;
    return 0;
}

void serial_write(const unsigned char *buf, int n)
{
    while (n--) Bconout(DEV_AUX, *buf++);
}
