// Cross-check helper for utils/sim/test_crosscheck.py. Pure ESP32 code only.
//   crosscheck emit   -> writes an AIRCRAFT frame built by the firmware code
//   crosscheck parse  <- reads frames on stdin with the firmware parser and
//                        prints "type len hexpayload" per valid frame
#include <stdio.h>
#include <string.h>

#include "aircraft.h"
#include "proto.h"

static int emit() {
  static uint8_t buf[proto::kMaxFrame];
  proto::Writer w(buf, proto::AIRCRAFT);
  w.u8(2);
  w.u16(7);
  Projection pr;
  pr.set(59.3293, 18.0686);

  AcIn a;
  a.icao = 0x4ACA12;
  a.callsign = "SAS1432 ";
  a.type = "A20N";
  a.hasAlt = true;
  a.altFt = 36000;
  a.hasTrack = true;
  a.track = 270;
  a.hasGs = true;
  a.gs = 450;
  a.hasVrate = true;
  a.vrateFpm = -1200;
  a.flags = AC_MLAT;
  int16_t x, y;
  pr.toDam(59.65, 17.95, x, y);  // Arlanda-ish
  writeRecord(w, a, x, y);

  AcIn b;
  b.icao = 0x000001;
  b.callsign = nullptr;  // no callsign: spaces
  b.type = "C172XX";     // truncated to 4
  b.hasAlt = true;
  b.flags = AC_GROUND | AC_EMERGENCY;
  pr.toDam(59.3293, 18.0686, x, y);
  writeRecord(w, b, x, y);

  size_t n = w.finish();
  fwrite(buf, 1, n, stdout);
  return 0;
}

// v2: one AIRCRAFT2 part with the same two aircraft, positions as lat/lon
static int emit2() {
  static uint8_t buf[proto::kMaxFrame];
  proto::Writer w(buf, 0x07);
  w.u8(0);
  w.u8(1);
  w.u16(42);
  w.u16(3);
  w.u8(2);
  AcIn a;
  a.icao = 0x4ACA12;
  a.callsign = "SAS1432 ";
  a.type = "A20N";
  a.lat = 59.64849;
  a.lon = 17.928829;
  a.hasAlt = true;
  a.altFt = 36000;
  a.hasTrack = true;
  a.track = 270;
  a.hasGs = true;
  a.gs = 450;
  a.hasVrate = true;
  a.vrateFpm = -1200;
  a.flags = AC_MLAT;
  a.reg = "SE-ROH";
  a.squawk = 1234;
  writeRecord2(w, a);
  AcIn b;
  b.icao = 0x000001;
  b.lat = -33.9;          // south and west: negative fields
  b.lon = -70.8;
  b.flags = AC_GROUND;
  writeRecord2(w, b);
  size_t n = w.finish();
  fwrite(buf, 1, n, stdout);
  return 0;
}

static int parse() {
  static proto::Parser p;
  int c;
  while ((c = getchar()) != EOF) {
    p.feed((uint8_t)c, 0);
    while (p.next()) {
      printf("%02x %u ", p.type(), p.payloadLen());
      for (unsigned i = 0; i < p.payloadLen(); i++) printf("%02x", p.payload()[i]);
      printf("\n");
      p.consume();
    }
  }
  return 0;
}

int main(int argc, char** argv) {
  if (argc == 2 && !strcmp(argv[1], "emit")) return emit();
  if (argc == 2 && !strcmp(argv[1], "emit2")) return emit2();
  if (argc == 2 && !strcmp(argv[1], "parse")) return parse();
  fprintf(stderr, "usage: crosscheck emit|parse\n");
  return 2;
}
