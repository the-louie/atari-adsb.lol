#include "filelink.h"

#include "tos.h"

static short in = -1, out = -1;
static long pos;

int filelink_present(void)
{
    static dta_t dta;
    Fsetdta(&dta);
    return Fsfirst("ESP32.IN", 0) == 0;
}

int filelink_open(void)
{
    long h = Fopen("ESP32.IN", FO_READ);
    if (h < 0) return -1;
    in = (short)h;
    h = Fopen("ESP32.OUT", FO_WRITE);
    if (h < 0) h = Fcreate("ESP32.OUT", 0);
    if (h < 0) {
        Fclose(in);
        in = -1;
        return -1;
    }
    out = (short)h;
    Fseek(0, out, 2);   /* append after anything already there */
    pos = 0;
    return 0;
}

int filelink_read(unsigned char *buf, int max)
{
    long size, n;
    if (in < 0) return 0;
    /* Seek every time: an emulator's host file layer may keep an
     * end-of-file flag until the position is set again. The simulator
     * empties the file when it restarts; start over then. */
    size = Fseek(0, in, 2);
    if (size < pos) pos = 0;
    if (size == pos) return 0;
    Fseek(pos, in, 0);
    n = Fread(in, (long)max, buf);
    if (n <= 0) return 0;
    pos += n;
    return (int)n;
}

void filelink_write(const unsigned char *buf, int n)
{
    if (out >= 0) Fwrite(out, (long)n, buf);
}

void filelink_close(void)
{
    if (in >= 0) Fclose(in);
    if (out >= 0) Fclose(out);
    in = out = -1;
}
