// Host-side checks for the pure protocol and record code:
//   g++ -std=c++17 -Isrc test/test_host.cpp src/proto.cpp src/aircraft.cpp && ./a.out
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "aircraft.h"
#include "area.h"
#include "baud.h"
#include "mapstore.h"
#include "ratelimit.h"
#include "proto.h"

static int fails;
#define CHECK(c)                                          \
  do {                                                    \
    if (!(c)) {                                           \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); \
      fails++;                                            \
    }                                                     \
  } while (0)

int main() {
  using namespace proto;
  CHECK(crc16((const uint8_t*)"123456789", 9) == 0x29B1);  // CCITT-FALSE check value

  // Round trip through the parser, with garbage and a corrupt frame first.
  static uint8_t f[kMaxFrame];
  Writer w(f, CMD_SETCENTER);
  w.i32(59329300);
  w.i32(-18068600);
  w.u16(20000);
  size_t n = w.finish();
  CHECK(n == 6 + 10 + 2);
  CHECK(f[0] == 'A' && f[1] == 'D' && f[2] == kVersion && f[4] == 0 && f[5] == 10);

  static Parser p;
  const uint8_t junk[] = {0x00, 'A', 'A', 'D', 1, 0x80, 0, 0, 0xDE, 0xAD};
  for (uint8_t b : junk) p.feed(b, 0);
  CHECK(!p.next());
  for (size_t i = 0; i < n; i++) p.feed(f[i], 0);
  CHECK(p.next());
  CHECK(p.type() == CMD_SETCENTER && p.payloadLen() == 10);
  CHECK((int32_t)rd32(p.payload()) == 59329300);
  CHECK((int32_t)rd32(p.payload() + 4) == -18068600);
  CHECK(rd16(p.payload() + 8) == 20000);
  p.consume();
  CHECK(!p.next());

  // A stale partial frame is dropped, then a following frame parses.
  static Parser q;
  const uint8_t part[] = {'A', 'D', 1, 0x84, 0x07, 0xD0};  // claims 2000 bytes
  for (uint8_t b : part) q.feed(b, 0);
  CHECK(!q.next());
  for (int t = 1000; t < 1010; t++) {
    q.poll(t);
    q.next();
  }
  Writer g(f, CMD_GETCONFIG);
  n = g.finish();
  for (size_t i = 0; i < n; i++) q.feed(f[i], 2000);
  CHECK(q.next() && q.type() == CMD_GETCONFIG);

  // Writer never runs past the frame.
  Writer big(f, AIRCRAFT);
  for (int i = 0; i < 3000; i++) big.u8(0);
  CHECK(big.overflow() && big.payloadLen() == kMaxPayload);

  // Projection matches mkmap.py: 1 deg north = 11057.4 dam, 1 deg east at
  // 59.3293 N = 111320*cos(59.3293)/10.
  Projection pr;
  pr.set(59.3293, 18.0686);
  int16_t x, y;
  CHECK(pr.toDam(60.3293, 18.0686, x, y) && x == 0 && y == 11057);
  CHECK(pr.toDam(59.3293, 19.0686, x, y) && y == 0 &&
        x == (int16_t)lround(111320.0 * cos(59.3293 * M_PI / 180) / 10));
  CHECK(!pr.toDam(65.0, 18.0, x, y));  // > 327 km north

  CHECK(parseIcao("4ca7b2") == 0x4CA7B2 && parseIcao("~4CA7B2") == 0x4CA7B2);

  // One 25-byte record with every field set.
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
  Writer r(f, AIRCRAFT);
  writeRecord(r, a, -1234, 5678);
  CHECK(r.payloadLen() == kRecordSize);
  const uint8_t* b = f + kHeader;
  CHECK(b[0] == 0x4A && b[1] == 0xCA && b[2] == 0x12);
  CHECK(!memcmp(b + 3, "SAS1432 ", 8));
  CHECK((int16_t)rd16(b + 11) == -1234 && (int16_t)rd16(b + 13) == 5678);
  CHECK(rd16(b + 15) == 1440);  // 36000 / 25
  CHECK(b[17] == 192);          // 270 deg
  CHECK(b[18] == 113);          // 450 / 4 rounded
  CHECK(b[19] == (AC_MLAT | AC_DESCEND));
  CHECK((int8_t)b[20] == -12);
  CHECK(!memcmp(b + 21, "A20N", 4));

  // v2 record: 39 bytes, lat/lon * 1e6 in the middle, same tail, then
  // registration and squawk
  {
    Writer r2(f, 0x07);
    AcIn c = a;
    c.lat = 59.64849;
    c.lon = -17.928829;
    c.reg = "SE-ROH";
    c.squawk = 1234;
    writeRecord2(r2, c);
    CHECK(r2.payloadLen() == kRecord2Size);
    const uint8_t* d = f + kHeader;
    CHECK((int32_t)rd32(d + 11) == 59648490);
    CHECK((int32_t)rd32(d + 15) == -17928829);
    CHECK(rd16(d + 19) == 1440 && d[21] == 192 && d[22] == 113);
    CHECK(!memcmp(d + 25, "A20N", 4));
    CHECK(!memcmp(d + 29, "SE-ROH  ", 8) && rd16(d + 37) == 1234);
  }

  // Area: query grid covers the area, one query when it fits
  {
    QueryPt q[kMaxQueries];
    CHECK(areaQueryPoints(59.3, 18.0, 300, q, kMaxQueries) == 1);
    int n = areaQueryPoints(62.0, 16.0, 900, q, kMaxQueries);
    CHECK(n == 13);
    CHECK(areaQueryPoints(62.0, 16.0, 700, q, kMaxQueries) == 7);
    n = areaQueryPoints(62.0, 16.0, 900, q, kMaxQueries);
    int uncovered = 0;
    for (int i = -40; i <= 40; i++)
      for (int j = -40; j <= 40; j++) {
        double lat = 62 + i * 900 / 40.0 / 110.574;
        double lon = 16 + j * 900 / 40.0 / (111.32 * cos(lat * M_PI / 180));
        if (!areaWithin(62, 16, lat, lon, 900)) continue;
        bool hit = false;
        for (int k = 0; k < n; k++) hit |= areaWithin(q[k].lat, q[k].lon, lat, lon, 463);
        uncovered += !hit;
      }
    CHECK(uncovered == 0);
  }
  // TrackSet: merge by ICAO, split into parts of 70
  {
    static TrackSet ts;
    AcIn c;
    for (int i = 0; i < 150; i++) {
      c.icao = 0x100 + i;
      c.lat = 60.0 + i / 1000.0;
      c.lon = 15.0;
      CHECK(ts.add(c));
    }
    c.icao = 0x100;
    c.lat = 61.5;
    ts.add(c);   // same ICAO again: replaces, no new entry
    CHECK(ts.count() == 150 && ts.parts() == 3);
    size_t len = ts.buildPart(f, 0, 9, 1);
    CHECK(len == 6 + 7 + 50 * 39 + 2);
    CHECK(f[kHeader] == 0 && f[kHeader + 1] == 3 && rd16(f + kHeader + 2) == 9 && f[kHeader + 6] == 50);
    CHECK((int32_t)rd32(f + kHeader + 7 + 11) == 61500000);   // replaced position
    len = ts.buildPart(f, 2, 9, 1);
    CHECK(f[kHeader + 6] == 50 && len == 6 + 7 + 50 * 39 + 2);
    ts.clear();
    CHECK(ts.parts() == 1 && ts.buildPart(f, 0, 10, 0) == 6 + 7 + 2);
    for (int i = 0; i < kMaxTracked + 5; i++) {
      c.icao = 0x10000 + i;
      ts.add(c);
    }
    CHECK(ts.count() == kMaxTracked);
  }
  // TrackSet: a track's callsign and position, filtering by callsign
  {
    static TrackSet ts;
    const char* names[4] = {"SAS1", "KLM2", nullptr, "SAS3"};
    AcIn c;
    for (int i = 0; i < 4; i++) {
      c.icao = 0x200 + i;
      c.callsign = names[i];
      c.lat = 59.5 + i;
      c.lon = -1.25;
      ts.add(c);
    }
    char cs[9];
    int32_t lat6, lon6;
    ts.track(1, cs, lat6, lon6);
    CHECK(!strcmp(cs, "KLM2") && lat6 == 60500000 && lon6 == -1250000);
    ts.track(2, cs, lat6, lon6);
    CHECK(cs[0] == 0);
    ts.keepIf([](const char* s) { return !strncmp(s, "SAS", 3); });
    CHECK(ts.count() == 2);
    ts.track(1, cs, lat6, lon6);
    CHECK(!strcmp(cs, "SAS3") && lat6 == 62500000);
    size_t len = ts.buildPart(f, 0, 1, 0);
    CHECK(f[kHeader + 6] == 2 && len == 6 + 7 + 2 * 39 + 2 && rd32(f + kHeader + 7 + 39 + 11) == 62500000);
  }

  // CMD_SETBAUD: supported rates; back to 19200 without a frame after a
  // switch, or on garbage at the faster rate
  {
    CHECK(BaudGuard::accept(115200) == 115200 && BaudGuard::accept(38400) == 38400);
    CHECK(BaudGuard::accept(9600) == 0 && BaudGuard::accept(230400) == 0);
    BaudGuard g;
    CHECK(g.rate() == 19200 && !g.poll(100000, 500));   // at 19200 garbage changes nothing
    g.switched(115200, 1000, 10);
    CHECK(!g.poll(2900, 10) && g.rate() == 115200);
    CHECK(g.poll(3001, 10) && g.rate() == 19200);        // nothing followed: back
    g.switched(115200, 5000, 10);
    g.frame(12);                                          // the Atari's HELLO arrived
    CHECK(!g.poll(60000, 27) && g.rate() == 115200);     // confirmed; 15 junk bytes are not enough
    CHECK(g.poll(60001, 28) && g.rate() == 19200);       // 16: the Atari probes at 19200
    // the parser counts skipped bytes
    Parser p;
    const uint8_t junk[5] = {1, 2, 3, 4, 5};
    for (uint8_t b : junk) p.feed(b, 0);
    CHECK(!p.next() && p.skipped() == 5);
  }

  // The map store: CRC-32 as zlib's, names from the NAME trailer, the
  // list in name order in pages, windows in 1 KB MAPDATA frames
  {
    const uint8_t abc[] = {'a', 'b', 'c'};
    CHECK(crc32Update(0, abc, 3) == 0x352441C2u);
    CHECK(crc32Update(crc32Update(0, abc, 1), abc + 1, 2) == 0x352441C2u);   // in pieces
    const uint8_t tail[] = {1, 2, 'N', 'A', 'M', 'E', 6, 'S', 'w', 'e', 'd', 'e', 'n'};
    char name[41];
    CHECK(mapTrailerName(tail, sizeof tail, name) && !strcmp(name, "Sweden"));
    CHECK(!mapTrailerName(tail, sizeof tail - 1, name));
    static MapIndex idx;
    MapEntry e;
    strcpy(e.name, "Sweden"); e.size = 320009; e.crc = 7; idx.add(e);
    strcpy(e.name, "Europe"); e.size = 432881; e.crc = 9; idx.add(e);
    idx.sort();
    CHECK(idx.count() == 2 && !strcmp(idx.get(0)->name, "Europe") && !idx.get(2));
    size_t len = idx.buildList(f, 0);
    const uint8_t* q = f + kHeader;
    CHECK(f[3] == 0x0A && rd16(q) == 2 && rd16(q + 2) == 0 && q[4] == 2);
    CHECK(rd16(q + 5) == 0 && rd32(q + 7) == 432881 && rd32(q + 11) == 9 && q[15] == 6 && !memcmp(q + 16, "Europe", 6));
    CHECK(len == kHeader + 5 + 2 * 11 + 6 + 6 + kTrailer);
    CHECK(idx.buildList(f, 2) == kHeader + 5 + kTrailer);   // past the end: none
    static uint8_t data[2500];
    for (int i = 0; i < 2500; i++) data[i] = (uint8_t)i;
    int frames = 0;
    uint32_t at = 0;
    mapWindowFrames(f, 1, 8192, data, sizeof data, [&](const uint8_t* fr, size_t n) {
      CHECK(fr[3] == 0x0B && rd16(fr + kHeader) == 1 && rd32(fr + kHeader + 2) == 8192 + at);
      at += n - kHeader - 6 - kTrailer;
      frames++;
    });
    CHECK(frames == 3 && at == 2500);
  }

  // RateGate: requests a gap apart; a 429 shuts it for backoff(n) times
  // the pause, 1x rising towards 5x, and widens the gap; answers wind it down
  {
    RateGate g(4000);
    CHECK(g.waitMs(100) == 0);
    g.take(100);
    CHECK(g.waitMs(100) == 4000 && g.waitMs(3000) == 1100 && g.waitMs(4100) == 0);
    g.take(1000);                     // taken early (after waiting): the slot after is 4 s on
    CHECK(g.waitMs(4100) == 4000);
    CHECK(g.throttled(10000, 120000) == 120000 && g.waitMs(10000) == 120000);   // first: 1x
    CHECK(g.throttled(130000, 120000) == 308400 && g.gapMs() == 10280);         // second: 2.57x
    for (int i = 0; i < 20; i++) g.throttled(500000, 120000);
    CHECK(g.throttled(500000, 120000) == 600000);                               // 5x at most
    CHECK(backoff100(0) == 100 && backoff100(1) == 100 && backoff100(3) == 353 &&
          backoff100(12) == 498 && backoff100(13) == 500);
    for (int i = 0; i < 22; i++) g.worked();
    CHECK(g.strikes() == 1 && g.gapMs() == 4000);
    g.worked();
    g.worked();
    CHECK(g.strikes() == 0);
    RateGate h(4000);
    CHECK(h.throttled(0xFFFFF000u, 120000) == 120000 && h.waitMs(0xFFFFF000u + 1000) == 119000);   // across the millis() wrap
  }

  printf(fails ? "%d FAILED\n" : "all passed\n", fails);
  return fails != 0;
}
