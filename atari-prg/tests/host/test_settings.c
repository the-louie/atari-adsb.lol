/* settings.c: CONFIG parsing, degree formatting, and the button actions
 * (Forget needs a second Enter). */
#include <string.h>

#include "../../src/rt.c"
#include "../../src/settings.c"
#include "../../src/ui_keys.c"
#include "check.h"

static ui_key key(unsigned char a, unsigned char sc)
{
    ui_key k;
    k.ascii = a;
    k.scan = sc;
    return k;
}

int main(void)
{
    static const unsigned char cfg[] = {2, 0x03, 0x89, 0x4b, 0x14, 0x01, 0x13, 0xb4, 0x78, 0x4e, 0x20,
                                        192, 168, 1, 42, 5, 'H', 'e', 'm', 'm', 'a'};
    esp_config c;
    settings_t s;
    char b[16];

    memset(&c, 0, sizeof c);
    CHECK(settings_parse(&c, cfg, 15) == -1 && !c.valid);
    CHECK(settings_parse(&c, cfg, sizeof cfg) == 0 && c.valid);
    CHECK(c.state == 2 && c.lat6 == 59329300 && c.lon6 == 18068600 && c.range_dam == 20000);
    CHECK(c.ip[0] == 192 && c.ip[3] == 42 && strcmp(c.ssid, "Hemma") == 0);
    CHECK(settings_parse(&c, cfg, sizeof cfg - 2) == 0 && strcmp(c.ssid, "Hem") == 0);

    settings_deg(b, 59329300, 1);
    CHECK(strcmp(b, "59.3293 N") == 0);
    settings_deg(b, -18068600, 0);
    CHECK(strcmp(b, "18.0686 W") == 0);
    settings_deg(b, 999960, 1);
    CHECK(strcmp(b, "1.0000 N") == 0);
    settings_deg(b, 5, 0);
    CHECK(strcmp(b, "0.0000 E") == 0);

    settings_open(&s);
    CHECK(settings_key(&s, key(KEY_ENTER, 0x1c)) == SET_CLOSE);
    CHECK(settings_key(&s, key(KEY_ESC, 1)) == SET_CLOSE);
    settings_key(&s, key(0, SC_LEFT));
    CHECK(settings_key(&s, key(KEY_ENTER, 0x1c)) == SET_NONE && s.confirm);
    CHECK(settings_key(&s, key(KEY_ENTER, 0x1c)) == SET_FORGET);
    settings_open(&s);
    settings_key(&s, key(0, SC_LEFT));
    settings_key(&s, key(KEY_ENTER, 0x1c));
    settings_key(&s, key(0, SC_LEFT));            /* moving away cancels the confirm */
    CHECK(!s.confirm && settings_key(&s, key(KEY_ENTER, 0x1c)) == SET_CHANGE);
    return CHECK_DONE();
}
