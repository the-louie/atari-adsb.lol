/* The application finds the ESP32 on Modem 2 (esp32sim on Hatari's SCC
 * channel B) on its first probe, switches the link to 57600 (CMD_SETBAUD),
 * and traffic arrives. t_port.check reads the simulator's side. */
#include "app.h"
#include "rt.h"
#include "serial.h"
#include "testlib.h"

static int on_frame(app_t *a)
{
    if (a->updates < 2) return 0;
    t_check(a->link.state == LK_UP && a->port == SERIAL_MODEM2 && Bconmap(-1) == SERIAL_MODEM2);
    t_check(a->link.hellos == 1);   /* found on the first probe */
    t_check(a->baud == 57600 && a->baud_state == 3);   /* switched and confirmed (BD_DONE) */
    return 1;
}

int main(void)
{
    static const app_opts o = {"C:\\STHLM.MAP", on_frame, 0, 0, 0, 0, 0};
    t_open();
    t_check(app_run(&o) == 0);
    t_check(Bconmap(-1) == SERIAL_MODEM1);   /* put back at exit */
    return t_done();
}
