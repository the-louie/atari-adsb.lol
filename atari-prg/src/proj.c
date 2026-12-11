#include "proj.h"

#include <stdint.h>

#include "rt.h"
#include "symbols.h"

long proj_mulsh(long a, unsigned long k, short s)
{
    /* |a| * k as a 64-bit hi:lo from four 16x16 multiplies, then round,
     * shift, and put the sign back. gcc would call __muldi3 (68020 code).
     * Fixed-width types keep it 32-bit on the host too. */
    int neg = a < 0;
    uint32_t ua = neg ? (uint32_t)0 - (uint32_t)a : (uint32_t)a;
    uint16_t a1 = (uint16_t)(ua >> 16), a0 = (uint16_t)ua;
    uint16_t k1 = (uint16_t)((uint32_t)k >> 16), k0 = (uint16_t)k;
    uint32_t lo = (uint32_t)mulu16(a0, k0), hi = (uint32_t)mulu16(a1, k1);
    uint32_t m1 = (uint32_t)mulu16(a1, k0), m2 = (uint32_t)mulu16(a0, k1), t;
    t = lo + (m1 << 16);
    hi += (m1 >> 16) + (t < lo);
    lo = t;
    t = lo + (m2 << 16);
    hi += (m2 >> 16) + (t < lo);
    lo = t;
    t = lo + ((uint32_t)1 << (s - 1));   /* round: + 2^(s-1), then >> s */
    hi += t < lo;
    lo = t;
    t = (lo >> s) | (hi << (32 - s));
    return neg ? -(long)t : (long)t;
}

unsigned long proj_cos(long lat6)
{
    unsigned long a = (unsigned long)(lat6 < 0 ? -lat6 : lat6);
    unsigned short d = (unsigned short)(a / 1000000UL);
    unsigned long f = a - (unsigned long)d * 1000000UL;   /* 0..999999 */
    long c0, c1;
    if (d >= 90) return 0;
    c0 = (long)sym_cos[d];
    c1 = (long)sym_cos[d + 1];
    /* c0 + (c1 - c0) * f / 1e6; |c1 - c0| <= 1144, so the product fits */
    return (unsigned long)(c0 - (long)(((c0 - c1) * (long)f + 500000L) / 1000000L));
}

void proj_init(proj_t *p, long lat0, long lon0, short unit_m)
{
    /* The 10 m constants scaled to the unit, rounded: exactly the table's
     * 100 m values too (tools/projref.py does the same) */
    unsigned long u = (unsigned long)unit_m;
    p->lat0 = lat0;
    p->lon0 = lon0;
    p->ky = (sym_k_lat[0] * 10 + u / 2) / u;
    p->kx = (unsigned long)proj_mulsh((long)((sym_k_lon[0] * 10 + u / 2) / u), proj_cos(lat0), 16);
}

int proj_point(const proj_t *p, long lat6, long lon6, short *x, short *y)
{
    long dlon = lon6 - p->lon0, dlat = lat6 - p->lat0, px, py;
    if (dlon > 180000000L) dlon -= 360000000L;
    if (dlon < -180000000L) dlon += 360000000L;
    px = proj_mulsh(dlon, p->kx, 24);
    py = proj_mulsh(dlat, p->ky, 24);
    if (px < -32768 || px > 32767 || py < -32768 || py > 32767) return 0;
    *x = (short)px;
    *y = (short)py;
    return 1;
}

void proj_unpoint(const proj_t *p, short x, short y, long *lat6, long *lon6)
{
    /* 2^32 / k: 1e-6 degrees per map unit, << 8 */
    *lat6 = p->lat0 + proj_mulsh(y, 0xffffffffUL / p->ky, 8);
    *lon6 = p->lon0 + proj_mulsh(x, 0xffffffffUL / p->kx, 8);
}
