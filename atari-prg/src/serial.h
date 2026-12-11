/* The ESP32 link on Modem 1 (BIOS AUX, MFP 68901) or Modem 2 (the SCC's
 * channel B on the Mega STE, TOS 2.x): 19200 8N1, no flow control.
 * serial_open() swaps in an 8 KB receive buffer: TOS's stock 256 bytes
 * overflow while a redraw keeps us from reading at 19200 baud. */
#ifndef SERIAL_H
#define SERIAL_H

#define SERIAL_RXBUF 8192

#define SERIAL_MODEM1 6    /* Bconmap device numbers */
#define SERIAL_MODEM2 7

int serial_open(void);     /* Modem 1; 0 on success */
/* Modem 1 or 2; nonzero when the port does not exist (TOS without
 * Bconmap, or no SCC) */
int serial_open_port(int port);
void serial_close(void);   /* restores buffer, speed, format and mapping */

/* Copies up to max received bytes into buf without blocking; returns the
 * number copied. Reads the IOREC ring directly: a BIOS call per byte
 * would cost a trap for every one of 1920 bytes a second. */
int serial_read(unsigned char *buf, int max);
void serial_write(const unsigned char *buf, int n);

/* The link rate (CMD_SETBAUD): 19200 on either port; 57600 or 115200 on
 * Modem 2 (the SCC clocked x64 or x32 from its 3.672 MHz RTxC: 57375 and
 * 114750, 0.4% off; the receive interrupt is sccrx.S's). The
 * MFP on Modem 1 stops at 19200 (timer D at its fastest; more needs a
 * hardware mod). Returns 0, or -1 for a rate the port cannot do. */
int serial_set_rate(long baud);

/* Bytes waiting; also, once, whether the ring ever filled (data lost). */
int serial_pending(void);
int serial_overflowed(void);

#endif
