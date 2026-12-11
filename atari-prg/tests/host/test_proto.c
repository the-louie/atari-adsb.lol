/* atari-prg/src/proto.c on the host: CRC, writer, and the resyncing parser. The
 * vectors match esp32-fw/test/test_host.cpp so both ends agree. */
#include <string.h>

#include "../../src/proto.c"
#include "check.h"

static pparser p;
static unsigned char f[PROTO_MAX_FRAME];

static void feed(pparser *q, const unsigned char *b, unsigned n, unsigned long t)
{
    while (n--) pp_feed(q, *b++, t);
}

int main(void)
{
    pwriter w;
    unsigned short n;
    int i;

    CHECK(proto_crc16((const unsigned char *)"123456789", 9, 0xFFFF) == 0x29B1);

    /* Fixed vector: an empty CMD_GETCONFIG, CRC computed independently. */
    pw_begin(&w, f, CMD_GETCONFIG);
    n = pw_finish(&w);
    {
        static const unsigned char want[] = {'A', 'D', 3, 0x84, 0, 0, 0x2b, 0x06};
        CHECK(n == 8 && memcmp(f, want, 8) == 0);
    }
    /* Another protocol version is framed, for the caller to report */
    {
        pparser q;
        f[2] = 1;
        pp_init(&q, 100);
        feed(&q, f, n, 0);
        CHECK(pp_next(&q) && pp_version(&q) == 1 && pp_type(&q) == CMD_GETCONFIG);
        f[2] = PROTO_VERSION;
    }

    pw_begin(&w, f, CMD_SETCENTER);
    pw_u32(&w, 59329300);
    pw_u32(&w, (unsigned long)-18068600L);
    pw_u16(&w, 20000);
    n = pw_finish(&w);
    CHECK(n == 18 && f[4] == 0 && f[5] == 10);

    /* Garbage, a false start, a corrupt frame, then the real one. */
    pp_init(&p, 100);
    {
        static const unsigned char junk[] = {0x00, 'A', 'A', 'D', 1, 0x80, 0, 0, 0xDE, 0xAD};
        feed(&p, junk, sizeof junk, 0);
    }
    CHECK(!pp_next(&p));
    CHECK(p.crc_errors == 1);
    feed(&p, f, n, 0);
    CHECK(pp_next(&p));
    CHECK(pp_type(&p) == CMD_SETCENTER && pp_len(&p) == 10);
    CHECK(rd32s(pp_payload(&p)) == 59329300);
    CHECK(rd32s(pp_payload(&p) + 4) == -18068600L);
    CHECK(rd16(pp_payload(&p) + 8) == 20000);
    pp_consume(&p);
    CHECK(!pp_next(&p) && p.len == 0);

    /* pp_feed_n: garbage, a frame and half another in one go, then the rest */
    {
        static unsigned char many[64 + 2 * PROTO_MAX_FRAME];
        unsigned short m = 0, k, took;
        pparser q;
        pp_init(&q, 100);
        many[m++] = 0x55;
        memcpy(many + m, f, n); m += n;
        memcpy(many + m, f, n); m += n;
        took = pp_feed_n(&q, many, (unsigned short)(1 + n + n / 2), 0);
        CHECK(took == 1 + n + n / 2);
        CHECK(pp_next(&q) && pp_type(&q) == CMD_SETCENTER);
        pp_consume(&q);
        CHECK(!pp_next(&q));
        k = pp_feed_n(&q, many + took, (unsigned short)(m - took), 0);
        CHECK(k == m - took && pp_next(&q) && pp_type(&q) == CMD_SETCENTER);
        pp_consume(&q);
        CHECK(!pp_next(&q) && q.len == 0);
    }

    /* Two frames arriving back to back are both found. */
    feed(&p, f, n, 0);
    feed(&p, f, n, 0);
    CHECK(pp_next(&p));
    pp_consume(&p);
    CHECK(pp_next(&p));
    pp_consume(&p);
    CHECK(!pp_next(&p));

    /* A partial frame claiming 2000 bytes goes stale and is dropped. */
    {
        static const unsigned char part[] = {'A', 'D', 1, 0x84, 0x07, 0xD0};
        feed(&p, part, sizeof part, 1000);
    }
    CHECK(!pp_next(&p));
    for (i = 0; i < 10; i++) {
        pp_poll(&p, 1050);      /* not stale yet */
        pp_next(&p);
    }
    CHECK(p.len == 6);
    for (i = 0; i < 10; i++) {
        pp_poll(&p, 1200);
        pp_next(&p);
    }
    CHECK(p.len == 0);
    pw_begin(&w, f, CMD_GETCONFIG);
    n = pw_finish(&w);
    feed(&p, f, n, 1300);
    CHECK(pp_next(&p) && pp_type(&p) == CMD_GETCONFIG);
    pp_consume(&p);

    /* A length above the frame limit is rejected at once. */
    {
        static const unsigned char huge[] = {'A', 'D', 1, 0x01, 0x08, 0x00};
        feed(&p, huge, sizeof huge, 2000);
    }
    CHECK(!pp_next(&p) && p.len < 6);

    /* The writer never runs past the frame. */
    pw_begin(&w, f, F_AIRCRAFT);
    for (i = 0; i < 3000; i++) pw_u8(&w, 0);
    CHECK(w.overflow && w.len == PROTO_MAX_PAYLOAD);

    /* Out of step: "AD" inside data with no plausible version or type
     * after it is dropped without a CRC (a CRC per candidate over 2 KB
     * fell behind the line for good) */
    {
        pparser q;
        static unsigned char junk[2000];
        unsigned short k;
        for (k = 0; k < sizeof junk; k += 4) {
            junk[k] = 'A';
            junk[k + 1] = 'D';
            junk[k + 2] = (unsigned char)(k & 1 ? 3 : 0x41 + (k & 7));   /* never a version 1-15 */
            junk[k + 3] = 0x20;
        }
        pp_init(&q, 100);
        for (k = 0; k < sizeof junk; k++) pp_feed(&q, junk[k], 0);
        CHECK(!pp_next(&q) && q.crc_errors == 0);
        for (k = 0; k < sizeof junk; k += 4) junk[k + 2] = 3;   /* version 3, type 0x20: no such type */
        pp_init(&q, 100);
        for (k = 0; k < sizeof junk; k++) pp_feed(&q, junk[k], 0);
        CHECK(!pp_next(&q) && q.crc_errors == 0);
    }
    return CHECK_DONE();
}
