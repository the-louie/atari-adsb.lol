// Routes for CMD_ROUTE: adsb.lol's route service (POST /api/0/routeset,
// the same API as adsb.im's) answers a list of flights with their
// airports. Parsing is pure C++ (ArduinoJson), so test/ runs it natively.
#pragma once
#include <stddef.h>
#include <stdint.h>

struct Route {
  char callsign[9] = "";
  char from[5] = "";   // IATA of the first airport, "" when unknown
  char to[5] = "";     // ... and of the last (multi-leg: the final one)
  bool plausible = false;
  int32_t fromLat6 = 0, fromLon6 = 0, toLat6 = 0, toLon6 = 0;   // degrees * 1e6
};

// The request body for one callsign at a position
size_t routeRequest(char* buf, size_t cap, const char* callsign, double lat, double lon);
// Fills r from an answer; false when the flight is not in it or has no
// airports (r keeps its callsign, from/to stay "")
bool routeParse(const char* json, size_t len, Route& r);

// CMD_FILTER: routes for many callsigns, one request per batch, kept in
// a cache so each callsign is asked once.
struct RoutePlane {
  char callsign[9];
  double lat, lon;
};
constexpr int kRouteBatch = 50;

// {"planes":[...]} for n planes; 0 when it does not fit in cap
size_t routeBatchRequest(char* buf, size_t cap, const RoutePlane* p, int n);

class RouteCache {
 public:
  struct Entry {
    char callsign[9];
    char from[5], to[5];   // "" when unknown
  };
  static constexpr int kSize = 512;
  const Entry* find(const char* callsign) const;
  // Adds or replaces; when full, the oldest entry goes
  void put(const char* callsign, const char* from, const char* to);
  // Whether the flight starts or ends at the IATA code
  bool matches(const char* callsign, const char* code) const;

 private:
  Entry e_[kSize];
  int n_ = 0, next_ = 0;
};

// Puts every flight of a routeset answer into the cache (those without
// two airports as unknown); returns how many, -1 when it does not parse
int routeParseAll(const char* json, size_t len, RouteCache& cache);
