/* Frame codec for the ESP32 link (PROTOCOL.md). Pure C, no TOS calls, so
 * atari-prg/tests/host builds it natively. The 68000 is big-endian like the wire, but
 * all reads still go through rd16/rd32: payload fields are not aligned. */
#ifndef PROTO_H
#define PROTO_H

#define PROTO_MAX_FRAME   2048
#define PROTO_HEADER      6
#define PROTO_TRAILER     2
#define PROTO_MAX_PAYLOAD (PROTO_MAX_FRAME - PROTO_HEADER - PROTO_TRAILER)
/* 3: AIRCRAFT2 records of 39 bytes (registration, squawk); 1 had 29 */
#define PROTO_VERSION     3

enum {
    F_AIRCRAFT = 0x01,
    F_STATUS = 0x02,
    F_HELLO = 0x03,
    F_SCAN_RESULT = 0x04,
    F_WIFI_RESULT = 0x05,
    F_CONFIG = 0x06,
    F_AIRCRAFT2 = 0x07,
    F_ROUTE = 0x08,
    F_BAUD = 0x09,
    F_MAPLIST = 0x0A,
    F_MAPDATA = 0x0B,
    CMD_HELLO = 0x80,
    CMD_SCAN = 0x81,
    CMD_CONNECT = 0x82,
    CMD_SETCENTER = 0x83,
    CMD_GETCONFIG = 0x84,
    CMD_FORGET = 0x85,
    CMD_SETAREA = 0x86,
    CMD_ROUTE = 0x87,
    CMD_FILTER = 0x88,
    CMD_SETBAUD = 0x89,
    CMD_MAPLIST = 0x8A,
    CMD_GETMAP = 0x8B
};

#define AC_RECORD_SIZE 25
#define AC_RECORD2_SIZE 39
#define AC_PART_MAX 50
#define AC_MAX 80

static inline unsigned short rd16(const unsigned char *p)
{
    return (unsigned short)(p[0] << 8 | p[1]);
}
static inline unsigned long rd32(const unsigned char *p)
{
    return (unsigned long)p[0] << 24 | (unsigned long)p[1] << 16 |
           (unsigned long)p[2] << 8 | p[3];
}

/* Signed reads. int is 32 bits on both the 68000 build and the host, so
 * the cast sign-extends correctly even where long is 64 bits (host tests). */
static inline short rd16s(const unsigned char *p) { return (short)rd16(p); }
static inline long rd32s(const unsigned char *p) { return (long)(int)rd32(p); }

/* CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF, no reflection or xorout. */
unsigned short proto_crc16(const unsigned char *p, unsigned short n, unsigned short crc);

/* Builds one frame in a caller-owned PROTO_MAX_FRAME buffer. Writes past
 * PROTO_MAX_PAYLOAD are dropped and set overflow. */
typedef struct {
    unsigned char *buf;
    unsigned short len;
    char overflow;
} pwriter;

void pw_begin(pwriter *w, unsigned char *buf, unsigned char type);
void pw_u8(pwriter *w, unsigned char v);
void pw_u16(pwriter *w, unsigned short v);
void pw_u32(pwriter *w, unsigned long v);
void pw_bytes(pwriter *w, const void *p, unsigned short n);
unsigned short pw_finish(pwriter *w); /* returns the whole frame's size */

/* Incremental receiver with the PROTOCOL.md resync rule: on bad magic,
 * length or CRC, drop one byte and rescan. Frames of any protocol version
 * come through (pp_version), so the caller can say it does not speak it. Times are in any
 * monotonic unit; stale_after says how long a partial frame may wait for
 * its next byte before being dropped a byte at a time. */
typedef struct {
    unsigned char buf[PROTO_MAX_FRAME];
    unsigned short len;
    unsigned short frame_len;
    unsigned long last;
    unsigned long stale_after;
    unsigned long crc_errors;
    unsigned long skipped;   /* bytes dropped while resyncing, ever */
} pparser;

void pp_init(pparser *p, unsigned long stale_after);
void pp_feed(pparser *p, unsigned char b, unsigned long now);
/* Many bytes at once: as many as fit (returns how many); then take every
 * frame with pp_next before feeding the rest. The same frames as pp_feed
 * a byte at a time, for a fraction of the calls. */
unsigned short pp_feed_n(pparser *p, const unsigned char *b, unsigned short n, unsigned long now);
void pp_poll(pparser *p, unsigned long now);
int pp_next(pparser *p);             /* 1 when a valid frame is at the front */
void pp_consume(pparser *p);         /* remove the frame pp_next reported */

static inline unsigned char pp_type(const pparser *p) { return p->buf[3]; }
static inline unsigned char pp_version(const pparser *p) { return p->buf[2]; }
static inline unsigned short pp_len(const pparser *p) { return rd16(p->buf + 4); }
static inline const unsigned char *pp_payload(const pparser *p) { return p->buf + PROTO_HEADER; }

#endif
