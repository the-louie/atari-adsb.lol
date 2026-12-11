// v2 area tracking, pure C++ (host-tested): which adsb.lol queries cover an
// area, whether a point lies in it, and the set of aircraft found, stored
// as ready-to-send 29-byte v2 records, merged by ICAO across queries.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "aircraft.h"

constexpr int kMaxTracked = 400;
constexpr double kQueryKm = 460;   // one 250 nm adsb.lol point query
constexpr int kMaxQueries = 19;   // a 1000 km area needs 13

struct QueryPt {
  double lat, lon;
};

// Equirectangular distance test, the same as the simulator's.
bool areaWithin(double lat0, double lon0, double lat, double lon, double radiusKm);
// One query at the centre when it fits, else a 600 km grid over the area.
int areaQueryPoints(double lat0, double lon0, double radiusKm, QueryPt* out, int max);

class TrackSet {
 public:
  void clear() { n_ = 0; }
  // Adds or replaces (same ICAO) an aircraft; false when full.
  bool add(const AcIn& a);
  int count() const { return n_; }
  int parts() const { return n_ ? (n_ + kPartMax - 1) / kPartMax : 1; }
  // One AIRCRAFT2 part as a whole frame in buf (kMaxFrame); returns its size.
  size_t buildPart(uint8_t* buf, int part, uint16_t update, uint16_t age) const;
  // Track i's callsign (trailing spaces cut; cs: 9 bytes) and position
  void track(int i, char* cs, int32_t& lat6, int32_t& lon6) const;
  // Keeps the tracks whose callsign keep(cs) accepts, in order
  template <class F>
  void keepIf(F keep) {
    int k = 0;
    for (int i = 0; i < n_; i++) {
      char cs[9];
      int32_t lat6, lon6;
      track(i, cs, lat6, lon6);
      if (!keep(cs)) continue;
      if (k != i) {
        memcpy(rec_[k], rec_[i], kRecord2Size);
        icao_[k] = icao_[i];
      }
      k++;
    }
    n_ = k;
  }

 private:
  uint8_t rec_[kMaxTracked][kRecord2Size];
  uint32_t icao_[kMaxTracked];
  int n_ = 0;
};
