#include "feed.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <vector>

#include "acstream.h"
#include "aircraft.h"
#include "area.h"
#include "net.h"
#include "proto.h"
#include "ratelimit.h"
#include "route.h"
#include "settings.h"

// The TLS handshake's limit in seconds. The framework waits 120 s, and
// http.setTimeout() does not shorten it. One of adsb.lol's servers was seen
// (2026-12-03, from the Pi) to accept the connection and then say nothing:
// a fetch that lands on it now fails after 5 s with ERR: 23 and is tried
// again at the next poll, not 2 minutes later.
static const unsigned long kHandshakeS = 5;

// adsb.lol sends no rate-limit headers; poll politely, never per frame.
static constexpr uint32_t kPollMs = 10000;
static constexpr uint32_t kRetryMs = 30000;
// Areas wider than one query (the whole-Sweden view) need several queries:
// update less often and space them out; adsb.lol answers bursts with 429.
static constexpr uint32_t kWidePollMs = 60000;
static constexpr uint32_t kQueryGapMs = 4000;
static constexpr uint32_t kRateLimitedMs = 120000;
// A new area (the Atari zoomed or panned) is fetched soon, but not sooner
// than this after the last fetch ended: zooming through several steps
// started a wide fetch for each, and adsb.lol answered 429 (2026-09-30).
// esp32sim keeps the same gaps.
static constexpr uint32_t kKickGapMs = 10000, kKickGapWideMs = 30000;
// api.adsb.lol (point queries and routeset alike) and adsb.im's routeset
static RateGate lolGate(kQueryGapMs), imGate(kQueryGapMs);
static const char* kRetryAfter[] = {"Retry-After"};   // HTTPClient::collectHeaders wants it non-const
static constexpr int kMaxRangeNm = 250;

static SemaphoreHandle_t lock;
static uint8_t ready[proto::kMaxFrame];
static size_t readyLen;
static String status, errNow;
static volatile bool paused, kick, ok, rateLimited;
// v2: filled by the task, handed to loop() whole
static TrackSet work, readySet;
static bool ready2;
static uint16_t updateNo;
static uint32_t readyAt;

struct Guard {
  Guard() { xSemaphoreTake(lock, portMAX_DELAY); }
  ~Guard() { xSemaphoreGive(lock); }
};

static void setStatus(const String& s) {
  Serial.println("feed: " + s);
  Guard g;
  status = s;
}

// The Atari's status line text for a failed request (docs/errors.md 2x)
static String httpError(int code) {
  if (code < 0) return "ERR: 23 Feed: " + HTTPClient::errorToString(code);
  if (code == 429) return "ERR: 21 Feed: HTTP 429, rate-limited";
  return "ERR: 22 Feed: HTTP " + String(code);
}

// A request slot on the gate, waiting up to a gap for it; false when it
// is further off (the gate is shut after a 429)
static bool gateTake(RateGate& g) {
  uint32_t w = g.waitMs(millis());
  if (w > g.gapMs()) return false;
  if (w) vTaskDelay(pdMS_TO_TICKS(w));
  g.take(millis());
  return true;
}

// The pause a 429 asks for (Retry-After, seconds), else ours
static uint32_t retryAfterMs(HTTPClient& http) {
  long s = http.header("Retry-After").toInt();
  return s > 0 ? (uint32_t)s * 1000 : kRateLimitedMs;
}

static bool num(JsonVariantConst v, double& out) {
  if (!v.is<double>()) return false;
  out = v.as<double>();
  return true;
}

static const JsonDocument& filter() {
  static JsonDocument f;
  if (f.isNull()) {
    JsonObject a = f["ac"].add<JsonObject>();
    for (const char* k : {"hex", "flight", "r", "t", "lat", "lon", "alt_baro", "alt_geom",
                          "gs", "track", "true_heading", "baro_rate", "geom_rate",
                          "emergency", "squawk", "mlat"})
      a[k] = true;
  }
  return f;
}

static AcIn decode(JsonObjectConst o) {
  AcIn a;
  a.icao = parseIcao(o["hex"]);
  a.callsign = o["flight"] | o["r"].as<const char*>();
  a.type = o["t"];
  a.lat = o["lat"];
  a.lon = o["lon"];

  double v;
  JsonVariantConst baro = o["alt_baro"];
  if (baro.is<const char*>() && !strcmp(baro, "ground")) {
    a.flags |= AC_GROUND;
    a.hasAlt = true;
  } else if (num(baro, v)) {
    a.hasAlt = true;
    a.altFt = lround(v);
  } else if (num(o["alt_geom"], v)) {
    a.hasAlt = true;
    a.altFt = lround(v);
    a.flags |= AC_ALT_GEOM;
  }
  a.hasTrack = num(o["track"], a.track) || num(o["true_heading"], a.track);
  a.hasGs = num(o["gs"], a.gs);
  if (num(o["baro_rate"], v) || num(o["geom_rate"], v)) {
    a.hasVrate = true;
    a.vrateFpm = lround(v);
  }
  const char* em = o["emergency"];
  const char* sq = o["squawk"];
  a.reg = o["r"];
  if (sq && strlen(sq) == 4 && strspn(sq, "01234567") == 4) a.squawk = (uint16_t)atoi(sq);
  if ((em && strcmp(em, "none")) ||
      (sq && (!strcmp(sq, "7500") || !strcmp(sq, "7600") || !strcmp(sq, "7700"))))
    a.flags |= AC_EMERGENCY;
  if (o["mlat"].size() > 0) a.flags |= AC_MLAT;
  return a;
}

// Just the fields decode() reads, for parsing one aircraft object at a time
static const JsonDocument& elemFilter() {
  static JsonDocument f;
  if (f.isNull())
    for (const char* k : {"hex", "flight", "r", "t", "lat", "lon", "alt_baro", "alt_geom",
                          "gs", "track", "true_heading", "baro_rate", "geom_rate",
                          "emergency", "squawk", "mlat"})
      f[k] = true;
  return f;
}

// acstream.h's reader over an HTTP body: waits for data, up to 10 s
struct StreamReader {
  Stream& s;
  explicit StreamReader(Stream& st) : s(st) {}
  bool wait() {
    uint32_t t0 = millis();
    while (!s.available()) {
      if (millis() - t0 > 10000) return false;
      delay(1);
    }
    return true;
  }
  int peek() { return wait() ? s.peek() : -1; }
  int read() { return wait() ? s.read() : -1; }
  size_t readBytes(char* b, size_t n) {
    size_t got = 0;
    while (got < n && wait()) got += s.readBytes(b + got, n - got);
    return got;
  }
};

static void applyFilter(TrackSet& set);

// v2: every aircraft within the area. One query when it fits; otherwise
// the covering queries from areaQueryPoints, spaced out. Each response is
// read one aircraft object at a time from the stream, so however many
// come back, only one is ever in memory; matches go straight into the
// TrackSet as ready-to-send records, merged by ICAO across queries.
static bool fetchArea(const Centre& c, String& err) {
  QueryPt q[kMaxQueries];
  double lat0 = c.lat6 / 1e6, lon0 = c.lon6 / 1e6;
  int n = areaQueryPoints(lat0, lon0, c.areaKm, q, kMaxQueries), seen = 0;
  int nm = n == 1 ? std::min(std::max((int)ceil(c.areaKm / 1.852), 1), kMaxRangeNm) : kMaxRangeNm;
  work.clear();
  for (int i = 0; i < n; i++) {
    char url[96];
    snprintf(url, sizeof url, "https://api.adsb.lol/v2/point/%.4f/%.4f/%d", q[i].lat, q[i].lon, nm);
    if (!gateTake(lolGate)) {   // shut after a 429: not even asked
      rateLimited = true;
      err = httpError(429);
      return false;
    }
    WiFiClientSecure tls;
    tls.setInsecure();   // public data; see fetchOnce
    tls.setHandshakeTimeout(kHandshakeS);
    HTTPClient http;
    http.useHTTP10(true);
    http.setTimeout(10000);
    http.setUserAgent("atari-adsb-esp32/0.2");
    if (!http.begin(tls, url)) {
      err = "ERR: 20 Feed: bad URL";
      return false;
    }
    http.collectHeaders(kRetryAfter, 1);
    int code = http.GET();
    if (code != 200) {
      if (code == 429) {   // stop at once: the whole update, and the gate
        rateLimited = true;
        Serial.printf("feed: 429, quiet for %u s\n", (unsigned)(lolGate.throttled(millis(), retryAfterMs(http)) / 1000));
      }
      err = httpError(code);
      http.end();
      return false;
    }
    lolGate.worked();   // answered: one strike less
    StreamReader r(http.getStream());
    acForEach(r, elemFilter(), [&](JsonObjectConst o) {
      if (!o["lat"].is<double>() || !o["lon"].is<double>()) return;
      AcIn a = decode(o);   // copied into the set at once, before doc is reused
      seen++;
      if (areaWithin(lat0, lon0, a.lat, a.lon, c.areaKm)) work.add(a);
    });
    http.end();
  }
  Serial.printf("feed: %d queries, %d seen, %d in area, heap %u\n", n, seen, work.count(),
                (unsigned)ESP.getFreeHeap());
  applyFilter(work);
  Guard g;
  readySet = work;
  ready2 = true;
  updateNo++;
  readyAt = millis();
  return true;
}

static bool fetchOnce(String& err) {
  Centre c = settingsCentre();
  int nm = std::min(std::max((int)ceil(c.rangeDam * 10.0 / 1852.0), 1), kMaxRangeNm);
  char url[96];
  snprintf(url, sizeof url, "https://api.adsb.lol/v2/point/%.4f/%.4f/%d", c.lat6 / 1e6,
           c.lon6 / 1e6, nm);

  if (!gateTake(lolGate)) {   // shut after a 429: not even asked
    rateLimited = true;
    err = httpError(429);
    return false;
  }
  WiFiClientSecure tls;
  // Public, unauthenticated data: skipping certificate checks saves shipping
  // a CA bundle. Nothing secret crosses this connection.
  tls.setInsecure();
  tls.setHandshakeTimeout(kHandshakeS);
  HTTPClient http;
  http.useHTTP10(true);  // no chunked encoding, so the stream parses directly
  http.setTimeout(10000);
  http.setUserAgent("atari-adsb-esp32/0.1");
  if (!http.begin(tls, url)) {
    err = "ERR: 20 Feed: bad URL";
    return false;
  }
  http.collectHeaders(kRetryAfter, 1);
  int code = http.GET();
  if (code != 200) {
    if (code == 429) {
      rateLimited = true;
      lolGate.throttled(millis(), retryAfterMs(http));
    }
    err = httpError(code);
    http.end();
    return false;
  }
  lolGate.worked();
  JsonDocument doc;
  DeserializationError je =
      deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter()));
  http.end();
  if (je) {
    err = String("ERR: 24 Feed: JSON ") + je.c_str();
    return false;
  }
  uint32_t fetched = millis();

  Projection proj;
  proj.set(c.lat6 / 1e6, c.lon6 / 1e6);
  struct Cand {
    AcIn a;
    int16_t x, y;
    int32_t d2;
  };
  std::vector<Cand> cands;
  JsonArrayConst ac = doc["ac"];
  cands.reserve(ac.size());
  for (JsonObjectConst o : ac) {
    if (!o["lat"].is<double>() || !o["lon"].is<double>()) continue;
    Cand k{decode(o), 0, 0, 0};
    if (!proj.toDam(k.a.lat, k.a.lon, k.x, k.y)) continue;
    k.d2 = (int32_t)k.x * k.x + (int32_t)k.y * k.y;
    cands.push_back(k);
  }
  // Nearest first, so the cap drops the aircraft at the edge of the map.
  std::sort(cands.begin(), cands.end(), [](const Cand& p, const Cand& q) { return p.d2 < q.d2; });
  size_t n = std::min(cands.size(), (size_t)kMaxAircraft);

  static uint8_t buf[proto::kMaxFrame];
  proto::Writer w(buf, proto::AIRCRAFT);
  w.u8(n);
  w.u16((millis() - fetched) / 1000);
  for (size_t i = 0; i < n; i++) writeRecord(w, cands[i].a, cands[i].x, cands[i].y);
  size_t len = w.finish();
  Serial.printf("feed: %u aircraft, sending %u, heap %u\n", (unsigned)cands.size(),
                (unsigned)n, (unsigned)ESP.getFreeHeap());

  Guard g;
  memcpy(ready, buf, len);
  readyLen = len;
  return true;
}

// CMD_ROUTE: one lookup at a time, done by the task between polls
static const char* const kRouteUrls[] = {"https://api.adsb.lol/api/0/routeset",
                                         "https://adsb.im/api/0/routeset"};
static volatile bool routeAsked;
static Route routeReq, routeDone;
static double routeLat, routeLon;
static bool routeReady;

// adsb.lol's service first; adsb.im's (same API) when that answers nothing
// (2026-09-26: adsb.lol's gave 201 with no body, adsb.im's the routes)
static void lookupRoute() {
  Route r;
  double lat, lon;
  {
    Guard g;
    r = routeReq;
    lat = routeLat;
    lon = routeLon;
  }
  char body[128];
  size_t n = routeRequest(body, sizeof body, r.callsign, lat, lon);
  for (int u = 0; u < 2; u++) {
    const char* url = kRouteUrls[u];
    RateGate& gate = u ? imGate : lolGate;
    if (!n) break;
    if (!gateTake(gate)) continue;   // that host is resting: the other one
    WiFiClientSecure tls;
    tls.setInsecure();   // public data; see fetchOnce
    tls.setHandshakeTimeout(kHandshakeS);
    HTTPClient http;
    http.setTimeout(10000);
    http.setUserAgent("atari-adsb-esp32/0.3");
    if (!http.begin(tls, url)) continue;
    http.addHeader("Content-Type", "application/json");
    http.collectHeaders(kRetryAfter, 1);
    int code = http.POST((uint8_t*)body, n);
    if (code == 429) gate.throttled(millis(), retryAfterMs(http));
    if (code >= 200 && code < 300) gate.worked();
    String ans = code >= 200 && code < 300 ? http.getString() : String();
    http.end();
    Serial.printf("route %s: %s HTTP %d, %u bytes\n", r.callsign, url, code, (unsigned)ans.length());
    if (ans.length() > 2 && routeParse(ans.c_str(), ans.length(), r)) break;
  }
  Guard g;
  routeDone = r;
  routeReady = true;
}

// CMD_FILTER: routes for the tracked callsigns, kRouteBatch a request,
// kept in routeCache (the feed task's alone)
static char filterCode[5];
static RouteCache routeCache;

// Asks for a batch; the callsigns the answer leaves out are cached as
// unknown. Nothing is cached when neither service answers.
static void lookupBatch(const RoutePlane* p, int n) {
  std::vector<char> body(n * 72 + 32);
  size_t len = routeBatchRequest(body.data(), body.size(), p, n);
  for (int u = 0; u < 2; u++) {
    const char* url = kRouteUrls[u];
    RateGate& gate = u ? imGate : lolGate;
    if (!len) break;
    if (!gateTake(gate)) continue;   // that host is resting: the other one
    WiFiClientSecure tls;
    tls.setInsecure();   // public data; see fetchOnce
    tls.setHandshakeTimeout(kHandshakeS);
    HTTPClient http;
    http.setTimeout(10000);
    http.setUserAgent("atari-adsb-esp32/0.3");
    if (!http.begin(tls, url)) continue;
    http.addHeader("Content-Type", "application/json");
    http.collectHeaders(kRetryAfter, 1);
    int code = http.POST((uint8_t*)body.data(), len);
    if (code == 429) gate.throttled(millis(), retryAfterMs(http));
    if (code >= 200 && code < 300) gate.worked();
    String ans = code >= 200 && code < 300 ? http.getString() : String();
    http.end();
    int got = ans.length() > 2 ? routeParseAll(ans.c_str(), ans.length(), routeCache) : -1;
    Serial.printf("routes: %d asked, %s HTTP %d, %d answered\n", n, url, code, got);
    if (got < 0) continue;
    for (int i = 0; i < n; i++)
      if (!routeCache.find(p[i].callsign)) routeCache.put(p[i].callsign, "", "");
    return;
  }
}

static void applyFilter(TrackSet& set) {
  char code[5];
  {
    Guard g;
    memcpy(code, filterCode, sizeof code);
  }
  if (!code[0]) return;
  static RoutePlane batch[kRouteBatch];
  int n = 0;
  for (int i = 0; i < set.count(); i++) {
    RoutePlane q;
    int32_t lat6, lon6;
    set.track(i, q.callsign, lat6, lon6);
    if (!q.callsign[0] || routeCache.find(q.callsign)) continue;
    bool dup = false;
    for (int k = 0; k < n && !dup; k++) dup = !strcmp(batch[k].callsign, q.callsign);
    if (dup) continue;
    q.lat = lat6 / 1e6;
    q.lon = lon6 / 1e6;
    batch[n++] = q;
    if (n == kRouteBatch) {
      lookupBatch(batch, n);
      n = 0;
    }
  }
  if (n) lookupBatch(batch, n);
  set.keepIf([&](const char* cs) { return routeCache.matches(cs, code); });
  Serial.printf("feed: %d from or to %s\n", set.count(), code);
}

void feedFilter(const char* code) {
  Guard g;
  strncpy(filterCode, code, 4);
  filterCode[4] = 0;
}

void feedRoute(const char* callsign, int32_t lat6, int32_t lon6) {
  Guard g;
  strncpy(routeReq.callsign, callsign, 8);
  routeReq.callsign[8] = 0;
  routeLat = lat6 / 1e6;
  routeLon = lon6 / 1e6;
  routeAsked = true;
}

bool feedTakeRoute(Route& r) {
  Guard g;
  if (!routeReady) return false;
  r = routeDone;
  routeReady = false;
  return true;
}

static void task(void*) {
  uint32_t lastEnd = 0, wait = 0;
  bool lastWide = false, fetched = false;
  String lastErr;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(100));
    if (paused || netState() != NetState::Online) continue;
    if (routeAsked) {   // the user is waiting on this one
      routeAsked = false;
      lookupRoute();
    }
    // The pause counts from the end of the last fetch; a kick (new area)
    // shortens it to the kick gap, never below
    uint32_t since = millis() - lastEnd;
    bool shorten = kick && !rateLimited;   // after a 429 the full pause holds
    if (fetched && since < (shorten ? (lastWide ? kKickGapWideMs : kKickGapMs) : wait)) continue;
    if (lolGate.waitMs(millis()) > lolGate.gapMs()) continue;   // shut after a 429 (a route lookup's too)
    kick = false;
    String err;
    Centre c = settingsCentre();
    rateLimited = false;
    if (c.areaKm ? fetchArea(c, err) : fetchOnce(err)) {
      if (!ok && lastErr.length()) setStatus("Feed restored");
      ok = true;
      lastErr = "";
      {
        Guard g;
        errNow = "";
      }
      wait = c.areaKm > kQueryKm ? kWidePollMs : kPollMs;
    } else {
      ok = false;
      if (err != lastErr) setStatus(err);
      lastErr = err;
      {
        Guard g;
        errNow = err;
      }
      wait = rateLimited ? lolGate.waitMs(millis()) : kRetryMs;   // 1.5x the pause, from the gate
    }
    fetched = true;
    lastEnd = millis();
    lastWide = c.areaKm > kQueryKm;
  }
}

void feedBegin() {
  lock = xSemaphoreCreateMutex();
  ok = true;  // not failed yet
  // Core 0, away from the loop() task that owns the Atari serial port.
  xTaskCreatePinnedToCore(task, "feed", 16384, nullptr, 1, nullptr, 0);
}

void feedPause(bool p) { paused = p; }
void feedKick() { kick = true; }
bool feedOk() { return ok; }

String feedError() {
  Guard g;
  return errNow;
}

bool feedTake(uint8_t* buf, size_t& len) {
  Guard g;
  if (!readyLen) return false;
  memcpy(buf, ready, readyLen);
  len = readyLen;
  readyLen = 0;
  return true;
}

bool feedTake2(TrackSet& out, uint16_t& update, uint16_t& age) {
  Guard g;
  if (!ready2) return false;
  out = readySet;
  update = updateNo;
  age = (millis() - readyAt) / 1000;
  ready2 = false;
  return true;
}

bool feedTakeStatus(String& msg) {
  Guard g;
  if (status.isEmpty()) return false;
  msg = status;
  status = "";
  return true;
}
