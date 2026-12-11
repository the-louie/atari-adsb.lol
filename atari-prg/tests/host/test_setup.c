/* setup.c state machine on the host, with a fake ESP32 on the send side. */
#include <string.h>

#include "../../src/proto.c"
#include "../../src/rt.c"
#include "../../src/setup.c"
#include "../../src/ui_keys.c"
#include "check.h"

static unsigned char sent_type, sent[128];
static unsigned short sent_len;
static int sends;

static void fake_send(unsigned char type, const unsigned char *p, unsigned short len)
{
    sent_type = type;
    memcpy(sent, p, len);
    sent_len = len;
    sends++;
}

static ui_key key(unsigned char a, unsigned char sc)
{
    ui_key k;
    k.ascii = a;
    k.scan = sc;
    return k;
}

static void type(setup_t *s, const char *str)
{
    while (*str) setup_key(s, key((unsigned char)*str++, 0), 0);
}

/* SCAN_RESULT: Hemma -48 WPA2, Office -66 WPA3-only, Cafe -80 open */
static const unsigned char scan_payload[] = {
    3,
    (unsigned char)-48, 1, 5, 'H', 'e', 'm', 'm', 'a',
    (unsigned char)-66, 3, 6, 'O', 'f', 'f', 'i', 'c', 'e',
    (unsigned char)-80, 0, 4, 'C', 'a', 'f', 'e'};

static setup_t s;

int main(void)
{
    static const unsigned char ok[] = {0, 192, 168, 1, 42};
    static const unsigned char bad[] = {1, 0, 0, 0, 0, 'W', 'r', 'o', 'n', 'g', ' ', 'p', 'a', 's', 's', 'w', 'o', 'r', 'd'};

    s.send = fake_send;
    setup_begin(&s, 1000);
    CHECK(s.state == SU_SCANNING && sent_type == CMD_SCAN && s.send == fake_send);

    setup_on_frame(&s, F_SCAN_RESULT, scan_payload, sizeof scan_payload, 1100);
    CHECK(s.state == SU_LIST && s.list.count == 3);
    CHECK(strcmp(s.names[0], "Hemma") == 0 && strcmp(s.rights[0], "-48") == 0);
    CHECK(strcmp(s.rights[1], "-66 WPA3") == 0 && strcmp(s.rights[2], "-80 open") == 0);

    /* WPA3-only is refused locally */
    setup_key(&s, key(0, SC_DOWN), 0);
    setup_key(&s, key(KEY_ENTER, 0x1c), 0);
    CHECK(s.state == SU_RESULT && !s.ok && strstr(s.message, "ERR: 35 WPA3") == s.message);
    setup_key(&s, key(' ', 0x39), 0);
    CHECK(s.state == SU_LIST);

    /* Hemma: password shorter than 8 is not sent; wrong one comes back */
    setup_key(&s, key(0, SC_UP), 0);
    setup_key(&s, key(KEY_ENTER, 0x1c), 0);
    CHECK(s.state == SU_PASSWORD && s.pass.masked);
    sends = 0;
    type(&s, "short");
    setup_key(&s, key(KEY_ENTER, 0x1c), 0);
    CHECK(s.state == SU_PASSWORD && sends == 0);
    type(&s, "pass");
    setup_key(&s, key(KEY_TAB, 0x0f), 0);
    CHECK(!s.pass.masked);
    setup_key(&s, key(KEY_ENTER, 0x1c), 2000);
    CHECK(s.state == SU_CONNECTING && sent_type == CMD_CONNECT);
    CHECK(sent_len == 1 + 5 + 1 + 9 && sent[0] == 5 && memcmp(sent + 1, "Hemma", 5) == 0);
    CHECK(sent[6] == 9 && memcmp(sent + 7, "shortpass", 9) == 0);
    CHECK(s.pass.len == 0 && s.pass.text[0] == 0);   /* not kept */
    setup_on_frame(&s, F_WIFI_RESULT, bad, sizeof bad, 2100);
    CHECK(s.state == SU_RESULT && !s.ok && strcmp(s.message, "ERR: 31 Wrong password") == 0);
    setup_key(&s, key(KEY_ENTER, 0x1c), 0);
    CHECK(s.state == SU_LIST);

    /* Open network: no password screen */
    setup_key(&s, key(0, SC_DOWN), 0);
    setup_key(&s, key(0, SC_DOWN), 0);
    setup_key(&s, key(KEY_ENTER, 0x1c), 3000);
    CHECK(s.state == SU_CONNECTING && sent[0] == 4 && sent[5] == 0);
    setup_on_frame(&s, F_WIFI_RESULT, ok, sizeof ok, 3100);
    CHECK(s.state == SU_RESULT && s.ok && strcmp(s.message, "Connected. Address 192.168.1.42") == 0);
    setup_key(&s, key(' ', 0x39), 0);
    CHECK(s.state == SU_DONE);

    /* Timeouts, rescan, Esc */
    setup_begin(&s, 5000);
    setup_tick(&s, 5000 + SETUP_SCAN_TIMEOUT + 1);
    CHECK(s.state == SU_RESULT && !s.ok);
    setup_key(&s, key(' ', 0x39), 6000);            /* no list yet: scans again */
    CHECK(s.state == SU_SCANNING);
    setup_on_frame(&s, F_SCAN_RESULT, scan_payload, sizeof scan_payload, 6100);
    sends = 0;
    setup_key(&s, key('r', 0x13), 6200);
    CHECK(s.state == SU_SCANNING && sends == 1 && sent_type == CMD_SCAN);
    setup_on_frame(&s, F_SCAN_RESULT, scan_payload, sizeof scan_payload, 6300);
    setup_key(&s, key(KEY_ESC, 1), 0);
    CHECK(s.state == SU_CANCELLED);

    /* A malformed scan result does not overrun */
    {
        static const unsigned char junk[] = {5, (unsigned char)-40, 1, 40, 'x'};
        setup_begin(&s, 7000);
        setup_on_frame(&s, F_SCAN_RESULT, junk, sizeof junk, 7001);
        CHECK(s.list.count == 0 && s.state == SU_RESULT);
    }
    return CHECK_DONE();
}
