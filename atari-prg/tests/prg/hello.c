/* HELLO.PRG: smallest real program through the whole chain (crt0, tos.h,
 * rt.c, libgcc subset). Prints the resolution and waits for a key, so it
 * can be tried by hand in Hatari or on the Mega STE. */
#include "tos.h"

int main(void)
{
    static const char *const names[] = {"ST Low", "ST Medium", "ST High"};
    short rez = Getrez();

    Cconws("\033E");  /* clear screen, cursor home (VT52) */
    Cconws("Hello from the Mega STE ADS-B radar build chain.\r\n");
    Cconws("Resolution: ");
    Cconws(rez >= 0 && rez <= 2 ? names[rez] : "unknown");
    Cconws("\r\nPress any key.\r\n");
    Crawcin();
    return 0;
}
