// acstream.h on the host with real responses: the recorded 231-aircraft
// fixture (Python's spacing), a live-format response (newline per object),
// an empty array, and a truncated one.
//   needs ArduinoJson: esp32-fw/.pio/libdeps/esp32dev/ArduinoJson/src
#include <stdio.h>
#include <string.h>

#include <fstream>
#include <sstream>
#include <string>

#include "acstream.h"

struct IsReader {
  std::istream& s;
  int peek() { return s.peek(); }
  int read() { return s.get(); }
  size_t readBytes(char* b, size_t n) { s.read(b, (std::streamsize)n); return (size_t)s.gcount(); }
};

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static int count(const std::string& text, int* withLat = nullptr) {
  JsonDocument filter;
  for (const char* k : {"hex", "lat", "lon", "flight"}) filter[k] = true;
  std::istringstream in(text);
  IsReader r{in};
  int lat = 0;
  int n = acForEach(r, filter, [&](JsonObjectConst o) { lat += o["lat"].is<double>(); });
  if (withLat) *withLat = lat;
  return n;
}

int main(int argc, char** argv) {
  std::ifstream f(argc > 1 ? argv[1] : "utils/sim/fixtures/sweden.json");
  std::stringstream all;
  all << f.rdbuf();
  int lat = 0;
  CHECK(count(all.str(), &lat) == 231 && lat == 231);
  CHECK(count("{\"ac\":[\n{\"hex\":\"a\",\"lat\":1,\"lon\":2},\n{\"hex\":\"b\",\"lat\":3.5,\"lon\":4}\n],\"now\":1}", &lat) == 2 && lat == 2);
  CHECK(count("{\"ac\":[],\"now\":1}") == 0);
  CHECK(count("{\"ac\": [ ] }") == 0);
  CHECK(count("{\"msg\":\"No error\"}") == -1);
  CHECK(count("{\"ac\":[{\"hex\":\"a\",\"lat\":1},{\"hex\":\"b\",\"la") == 1);   // cut off
  printf(fails ? "%d FAILED\n" : "all passed\n", fails);
  return fails != 0;
}
