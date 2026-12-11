#include "area.h"

#include <math.h>
#include <string.h>

bool areaWithin(double lat0, double lon0, double lat, double lon, double radiusKm) {
  double dy = (lat - lat0) * 110.574;
  double dx = (lon - lon0) * 111.320 * cos(lat0 * M_PI / 180.0);
  return dx * dx + dy * dy <= radiusKm * radiusKm;
}

int areaQueryPoints(double lat0, double lon0, double radiusKm, QueryPt* out, int max) {
  // Same layout as utils/sim/esp32sim.py query_points: hexagonal, 440 km apart
  // (under the 463 km a query reaches, since longitude degrees shrink
  // northwards), each row scaled at its own latitude.
  if (radiusKm <= kQueryKm) {
    out[0] = {lat0, lon0};
    return 1;
  }
  const double r = 440.0, dx = r * sqrt(3.0), dy = r * 1.5;
  int span = (int)ceil(radiusKm / dy) + 1, n = 0;
  for (int i = -span; i <= span; i++) {
    double lat = lat0 + i * dy / 110.574;
    double kmLon = 111.320 * cos(lat * M_PI / 180.0);
    for (int j = -span - 2; j <= span + 2; j++) {
      double x = j * dx + ((i & 1) ? dx / 2 : 0);
      if (n < max && hypot(x, i * dy) <= radiusKm + r) out[n++] = {lat, lon0 + x / kmLon};
    }
  }
  return n;
}

bool TrackSet::add(const AcIn& a) {
  int i = 0;
  while (i < n_ && icao_[i] != a.icao) i++;
  if (i == n_) {
    if (n_ == kMaxTracked) return false;
    n_++;
  }
  icao_[i] = a.icao;
  // Encode through a frame writer, then keep just the record bytes
  static uint8_t scratch[proto::kMaxFrame];
  proto::Writer w(scratch, 0x07);
  writeRecord2(w, a);
  memcpy(rec_[i], scratch + proto::kHeader, kRecord2Size);
  return true;
}

size_t TrackSet::buildPart(uint8_t* buf, int part, uint16_t update, uint16_t age) const {
  int first = part * kPartMax, n = n_ - first;
  if (n > kPartMax) n = kPartMax;
  if (n < 0) n = 0;
  proto::Writer w(buf, 0x07);
  w.u8(part);
  w.u8(parts());
  w.u16(update);
  w.u16(age);
  w.u8(n);
  for (int i = 0; i < n; i++) w.bytes(rec_[first + i], kRecord2Size);
  return w.finish();
}

void TrackSet::track(int i, char* cs, int32_t& lat6, int32_t& lon6) const {
  const uint8_t* r = rec_[i];
  int n = 8;
  memcpy(cs, r + 3, 8);
  while (n && cs[n - 1] == ' ') n--;
  cs[n] = 0;
  lat6 = (int32_t)proto::rd32(r + 11);
  lon6 = (int32_t)proto::rd32(r + 15);
}
