#include "aircraft.h"

#include <math.h>

static long clampl(long v, long lo, long hi) { return v < lo ? lo : v > hi ? hi : v; }

void Projection::set(double lat, double lon) {
  lat0 = lat;
  lon0 = lon;
  mPerDegLon = kMPerDegLonEq * cos(lat * M_PI / 180.0);
}

bool Projection::toDam(double lat, double lon, int16_t& x, int16_t& y) const {
  double dlon = lon - lon0;
  if (dlon > 180) dlon -= 360;
  if (dlon < -180) dlon += 360;
  long xd = lround(dlon * mPerDegLon / 10.0);
  long yd = lround((lat - lat0) * kMPerDegLat / 10.0);
  if (xd < -32768 || xd > 32767 || yd < -32768 || yd > 32767) return false;
  x = (int16_t)xd;
  y = (int16_t)yd;
  return true;
}

uint32_t parseIcao(const char* hex) {
  if (!hex) return 0;
  if (*hex == '~') hex++;
  uint32_t v = 0;
  for (int i = 0; i < 6 && hex[i]; i++) {
    char c = hex[i];
    int d = c >= '0' && c <= '9' ? c - '0'
            : c >= 'a' && c <= 'f' ? c - 'a' + 10
            : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                   : -1;
    if (d < 0) break;
    v = v << 4 | d;
  }
  return v & 0xFFFFFF;
}

// Everything after the position, shared by both record versions.
static void writeTail(proto::Writer& w, const AcIn& a) {
  uint8_t flags = a.flags;
  // 300 ft/min dead band so level flight with jitter is not "climbing".
  if (a.hasVrate && a.vrateFpm >= 300) flags |= AC_CLIMB;
  if (a.hasVrate && a.vrateFpm <= -300) flags |= AC_DESCEND;
  w.i16(a.hasAlt ? (int16_t)clampl(lround(a.altFt / 25.0), -32768, 32767) : 0);
  w.u8(a.hasTrack ? (uint8_t)(lround(a.track * 256.0 / 360.0) & 0xFF) : 0);
  w.u8(a.hasGs ? (uint8_t)clampl(lround(a.gs / 4.0), 0, 255) : 0);
  w.u8(flags);
  w.i8(a.hasVrate ? (int8_t)clampl(lround(a.vrateFpm / 100.0), -128, 127) : 0);
  w.padded(a.type, kTypeWidth);
}

void writeRecord2(proto::Writer& w, const AcIn& a) {
  w.u8(a.icao >> 16);
  w.u8(a.icao >> 8);
  w.u8(a.icao);
  w.padded(a.callsign, 8);
  w.i32((int32_t)lround(a.lat * 1e6));
  w.i32((int32_t)lround(a.lon * 1e6));
  writeTail(w, a);
  w.padded(a.reg, 8);
  w.u16(a.squawk);
}

void writeRecord(proto::Writer& w, const AcIn& a, int16_t x, int16_t y) {
  w.u8(a.icao >> 16);
  w.u8(a.icao >> 8);
  w.u8(a.icao);
  w.padded(a.callsign, 8);
  w.i16(x);
  w.i16(y);
  writeTail(w, a);
}
