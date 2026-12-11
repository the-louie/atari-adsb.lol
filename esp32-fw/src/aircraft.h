// Aircraft projection and the 25-byte wire record. Pure C++ with no Arduino
// dependencies, so test/ can build it natively.
#pragma once
#include <stdint.h>

#include "proto.h"

constexpr int kMaxAircraft = 80;
constexpr int kRecordSize = 25;
constexpr int kTypeWidth = 4;  // PROTOCOL.md actype width

enum AcFlags : uint8_t {
  AC_GROUND = 1 << 0,
  AC_EMERGENCY = 1 << 1,
  AC_MLAT = 1 << 2,
  AC_CLIMB = 1 << 3,
  AC_DESCEND = 1 << 4,
  AC_ALT_GEOM = 1 << 5,
};

// One aircraft as read from adsb.lol, before encoding. Strings may be null.
struct AcIn {
  uint32_t icao = 0;
  const char* callsign = nullptr;
  const char* type = nullptr;
  double lat = 0, lon = 0;
  bool hasAlt = false;
  int32_t altFt = 0;
  bool hasTrack = false;
  double track = 0;
  bool hasGs = false;
  double gs = 0;
  bool hasVrate = false;
  int32_t vrateFpm = 0;
  uint8_t flags = 0;  // AC_GROUND, AC_EMERGENCY, AC_MLAT, AC_ALT_GEOM
  const char* reg = nullptr;   // v2 only
  uint16_t squawk = 0xFFFF;    // the four digits as decimal; 0xFFFF: none
};

// Equirectangular projection around the centre. The constants must match
// utils/maps/mkmap.py exactly, or aircraft drift off the coastline.
struct Projection {
  static constexpr double kMPerDegLat = 110574.0;
  static constexpr double kMPerDegLonEq = 111320.0;
  double lat0 = 0, lon0 = 0, mPerDegLon = 0;

  void set(double lat, double lon);
  // Decametres east/north of centre; false if outside int16 range.
  bool toDam(double lat, double lon, int16_t& x, int16_t& y) const;
};

// "4ca7b2" or "~4ca7b2" (non-ICAO / TIS-B) -> 24-bit address.
uint32_t parseIcao(const char* hex);

void writeRecord(proto::Writer& w, const AcIn& a, int16_t x, int16_t y);

// v2 (PROTOCOL.md AIRCRAFT2): 39 bytes, position as lat/lon * 1e6, then
// registration and squawk.
constexpr int kRecord2Size = 39;
constexpr int kPartMax = 50;
void writeRecord2(proto::Writer& w, const AcIn& a);
