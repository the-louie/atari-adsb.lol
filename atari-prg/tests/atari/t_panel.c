/* panel_details in each resolution, for two aircraft: SAS1432 from a v2
 * record (route, registration, squawk, position, MLAT, climbing) and one without a callsign, on the
 * ground, declaring an emergency, from a v1 record. t_panel.check draws
 * the same with tools/sceneref.py. Keep the values in sync with it. */
#include "dump.h"
#include "fontdump.h"
#include "gfx.h"
#include "panel.h"
#include "proj.h"
#include "proto.h"
#include "rt.h"
#include "testlib.h"
#include "text.h"

static traffic_t t;

int main(void)
{
    static unsigned char q[7 + AC_RECORD2_SIZE], v1[3 + AC_RECORD_SIZE];
    unsigned char *r = q + 7;
    long lat = 59648490L, lon = 17928829L;
    screen_t *s;
    mapview_t v;
    proj_t pr;
    int complete;

    t_open();
    t_check(screen_init() == 0);
    s = screen_back();
    t_check(text_init(s) == 0);
    dump_font();
    proj_init(&pr, 59329300L, 18068600L, 100);
    traffic_init(&t, 3000);
    q[1] = 1; q[6] = 1;
    memset(r, ' ', AC_RECORD2_SIZE);
    r[0] = 0x4A; r[1] = 0xCA; r[2] = 0x12;
    memcpy(r + 3, "SAS1432", 7);
    r[11] = (unsigned char)(lat >> 24); r[12] = (unsigned char)(lat >> 16);
    r[13] = (unsigned char)(lat >> 8); r[14] = (unsigned char)lat;
    r[15] = (unsigned char)(lon >> 24); r[16] = (unsigned char)(lon >> 16);
    r[17] = (unsigned char)(lon >> 8); r[18] = (unsigned char)lon;
    r[19] = 0x05; r[20] = 0xA0; r[21] = 192; r[22] = 113; r[23] = AF_MLAT; r[24] = 12;
    memcpy(r + 25, "A20N", 4);
    memcpy(r + 29, "SE-ROH", 6);
    r[37] = 1234 >> 8; r[38] = 1234 & 0xff;
    t_check(traffic_update2(&t, q, sizeof q, 1000, &pr, &complete) == 1);
    v1[0] = 1;
    r = v1 + 3;
    memset(r, ' ', AC_RECORD_SIZE);
    r[0] = 0x00; r[1] = 0xBE; r[2] = 0xEF;
    r[11] = 0xFC; r[12] = 0x18; r[13] = 0x03; r[14] = 0xE8;   /* -1000, 1000 */
    r[17] = 64; r[18] = 3; r[19] = AF_GROUND | AF_EMERGENCY; r[20] = (unsigned char)-5;
    memcpy(r + 21, "C172", 4);
    t_check(traffic_update(&t, v1, sizeof v1, 1200) == 1);

    mv_init(&v, s, panel_width(s), 0, s->width - panel_width(s), s->height - 10, 0, 0, 2000);
    gfx_clear(s, 0);
    panel_draw(s, v.ah);
    panel_details(s, v.ah, &t.ac[0], &v, 100, 1000 + 3 * 200, "ARN", "CDG");
    screen_flip();
    t_check(dump_screen("C:\\SAS.BIN") == 0);
    s = screen_back();
    gfx_clear(s, 0);
    panel_draw(s, v.ah);
    panel_details(s, v.ah, &t.ac[1], &v, 100, 1200 + 61 * 200, "", "");
    screen_flip();
    t_check(dump_screen("C:\\GND.BIN") == 0);
    screen_exit();
    return t_done();
}
