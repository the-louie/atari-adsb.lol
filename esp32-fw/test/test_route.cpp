// route.cpp natively (ArduinoJson from PlatformIO's libdeps): the answer
// shape adsb.im gave on 2026-09-26, an unknown flight, multi-leg routes.
#include <stdio.h>
#include <string.h>

#include "../src/route.cpp"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

int main() {
  const char* ans =
      "[{\"_airport_codes_iata\":\"ARN-CDG\",\"_airports\":[{\"iata\":\"ARN\",\"icao\":\"ESSA\","
      "\"lat\":59.651901,\"lon\":17.9186},{\"iata\":\"CDG\",\"icao\":\"LFPG\",\"lat\":49.012798,\"lon\":2.55}],\"callsign\":\"SAS579\",\"plausible\":true},"
      "{\"_airport_codes_iata\":\"unknown\",\"_airports\":[],\"callsign\":\"SEMLT\"},"
      "{\"_airports\":[{\"iata\":\"OPO\"},{\"iata\":\"BCN\"},{\"iata\":\"ARN\"}],\"callsign\":\"RYR49SQ\","
      "\"plausible\":false}]";
  Route r;
  strcpy(r.callsign, "SAS579");
  CHECK(routeParse(ans, strlen(ans), r) && !strcmp(r.from, "ARN") && !strcmp(r.to, "CDG") && r.plausible);
  CHECK(r.fromLat6 == 59651901 && r.fromLon6 == 17918600 && r.toLat6 == 49012798 && r.toLon6 == 2550000);
  strcpy(r.callsign, "SEMLT");
  CHECK(!routeParse(ans, strlen(ans), r) && !r.from[0]);
  strcpy(r.callsign, "RYR49SQ");
  CHECK(routeParse(ans, strlen(ans), r) && !strcmp(r.from, "OPO") && !strcmp(r.to, "ARN") && !r.plausible);
  strcpy(r.callsign, "NOSUCH");
  CHECK(!routeParse(ans, strlen(ans), r));
  CHECK(!routeParse("", 0, r));   // adsb.lol's empty 201
  char body[128];
  CHECK(routeRequest(body, sizeof body, "SAS579", 58.903931, 16.698486) > 0 &&
        !strcmp(body, "{\"planes\":[{\"callsign\":\"SAS579\",\"lat\":58.903931,\"lng\":16.698486}]}"));
  // CMD_FILTER: a batch request, the answer into the cache
  RoutePlane planes[2] = {{"SAS579", 59.5, 18.25}, {"SEMLT", 60, 17}};
  CHECK(routeBatchRequest(body, sizeof body, planes, 2) > 0 &&
        !strcmp(body, "{\"planes\":[{\"callsign\":\"SAS579\",\"lat\":59.500000,\"lng\":18.250000},"
                      "{\"callsign\":\"SEMLT\",\"lat\":60.000000,\"lng\":17.000000}]}"));
  CHECK(routeBatchRequest(body, 40, planes, 2) == 0);   // does not fit
  static RouteCache cache;
  CHECK(routeParseAll(ans, strlen(ans), cache) == 3);
  CHECK(cache.matches("SAS579", "ARN") && cache.matches("SAS579", "CDG") && !cache.matches("SAS579", "OPO"));
  CHECK(cache.matches("RYR49SQ", "ARN") && cache.matches("RYR49SQ", "OPO") && !cache.matches("RYR49SQ", "BCN"));
  CHECK(cache.find("SEMLT") && !cache.find("SEMLT")->from[0] && !cache.matches("SEMLT", "ARN"));
  CHECK(!cache.find("NOSUCH") && !cache.matches("NOSUCH", "ARN") && !cache.matches("SAS579", ""));
  CHECK(routeParseAll("", 0, cache) == -1 && routeParseAll("{}", 2, cache) == -1);
  char cs[9];
  for (int i = 0; i < RouteCache::kSize; i++) {   // full: the oldest (SAS579) goes first
    snprintf(cs, sizeof cs, "X%d", i);
    cache.put(cs, "ARN", "LLA");
  }
  CHECK(!cache.find("SAS579") && cache.find("X0") && cache.matches("X511", "LLA"));
  printf(fails ? "route: %d FAILED\n" : "route: ok\n", fails);
  return fails != 0;
}
