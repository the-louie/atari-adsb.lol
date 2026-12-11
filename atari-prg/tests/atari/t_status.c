/* status.c: the right-hand summary for each link state, and the bar drawn
 * over existing pixels with a long message cut to fit. t_status.check
 * renders the expected bar on the host. */
#include "dump.h"
#include "fontdump.h"
#include "gfx.h"
#include "rt.h"
#include "status.h"
#include "testlib.h"

static int is(const status_t *st, const char *want)
{
    char buf[32];
    status_right(st, buf);
    return strlen(buf) == strlen(want) && memcmp(buf, want, strlen(want)) == 0;
}

int main(void)
{
    screen_t *s;
    status_t st;

    t_open();
    t_check(screen_init() == 0);
    s = screen_back();
    t_check(text_init(s) == 0);
    t_check(status_height() == text_height() + 2);

    memset(&st, 0, sizeof st);
    st.link = LINK_NONE;
    t_check(is(&st, "ERR: 01"));
    st.link = LINK_CONNECTING;
    t_check(is(&st, "CONNECTING"));
    st.link = LINK_ONLINE;
    st.aircraft = 23;
    st.age_s = -1;
    t_check(is(&st, "23 AC  |"));
    st.age_s = 4;
    st.spin = 3;   /* the spinner: a step per update */
    t_check(is(&st, "23 AC  4s  \\"));
    st.spin = 0;
    t_check(is(&st, "23 AC  4s  |"));
    st.link = LINK_FEEDERR;
    st.age_s = 12345;
    t_check(is(&st, "23 AC  >999s  ERR: 20"));

    gfx_clear(s, 1);   /* the bar must paint over whatever is there */
    st.link = LINK_ONLINE;
    st.age_s = 4;
    memcpy(st.msg, "Online: Hemma 192.168.1.42 and a much longer tail that cannot fit", 65);
    st.msg[64] = 0;
    status_draw(s, &st);

    dump_font();
    screen_flip();
    t_check(dump_screen("C:\\SCREEN.BIN") == 0);
    screen_exit();
    return t_done();
}
