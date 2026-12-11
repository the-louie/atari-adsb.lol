#include "route.h"

#include <ArduinoJson.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

size_t routeRequest(char* buf, size_t cap, const char* callsign, double lat, double lon) {
  int n = snprintf(buf, cap, "{\"planes\":[{\"callsign\":\"%s\",\"lat\":%.6f,\"lng\":%.6f}]}", callsign,
                   lat, lon);
  return n < 0 || (size_t)n >= cap ? 0 : (size_t)n;
}

static void copyCode(char* dst, const char* src) {
  size_t n = src ? strlen(src) : 0;
  if (n > 4) n = 4;
  memcpy(dst, src ? src : "", n);
  dst[n] = 0;
}

bool routeParse(const char* json, size_t len, Route& r) {
  JsonDocument doc;
  r.from[0] = r.to[0] = 0;
  r.plausible = false;
  r.fromLat6 = r.fromLon6 = r.toLat6 = r.toLon6 = 0;
  if (deserializeJson(doc, json, len)) return false;
  for (JsonObjectConst e : doc.as<JsonArrayConst>()) {
    const char* cs = e["callsign"];
    if (!cs || strcmp(cs, r.callsign)) continue;
    JsonArrayConst ports = e["_airports"];
    if (ports.size() < 2) return false;
    JsonObjectConst a = ports[0], b = ports[ports.size() - 1];
    copyCode(r.from, a["iata"]);
    copyCode(r.to, b["iata"]);
    r.fromLat6 = (int32_t)lround((a["lat"] | 0.0) * 1e6);
    r.fromLon6 = (int32_t)lround((a["lon"] | 0.0) * 1e6);
    r.toLat6 = (int32_t)lround((b["lat"] | 0.0) * 1e6);
    r.toLon6 = (int32_t)lround((b["lon"] | 0.0) * 1e6);
    r.plausible = e["plausible"] | false;
    return r.from[0] && r.to[0];
  }
  return false;
}

size_t routeBatchRequest(char* buf, size_t cap, const RoutePlane* p, int n) {
  size_t at = 0;
  int k = snprintf(buf, cap, "{\"planes\":[");
  if (k < 0 || (size_t)k >= cap) return 0;
  at = k;
  for (int i = 0; i < n; i++) {
    k = snprintf(buf + at, cap - at, "%s{\"callsign\":\"%s\",\"lat\":%.6f,\"lng\":%.6f}", i ? "," : "",
                 p[i].callsign, p[i].lat, p[i].lon);
    if (k < 0 || (size_t)k >= cap - at) return 0;
    at += k;
  }
  k = snprintf(buf + at, cap - at, "]}");
  if (k < 0 || (size_t)k >= cap - at) return 0;
  return at + k;
}

const RouteCache::Entry* RouteCache::find(const char* callsign) const {
  for (int i = 0; i < n_; i++)
    if (!strcmp(e_[i].callsign, callsign)) return &e_[i];
  return nullptr;
}

void RouteCache::put(const char* callsign, const char* from, const char* to) {
  Entry* e = const_cast<Entry*>(find(callsign));
  if (!e) {
    e = &e_[next_];
    next_ = (next_ + 1) % kSize;
    if (n_ < kSize) n_++;
  }
  strncpy(e->callsign, callsign, 8);
  e->callsign[8] = 0;
  copyCode(e->from, from);
  copyCode(e->to, to);
}

bool RouteCache::matches(const char* callsign, const char* code) const {
  const Entry* e = find(callsign);
  return e && code[0] && (!strcmp(e->from, code) || !strcmp(e->to, code));
}

int routeParseAll(const char* json, size_t len, RouteCache& cache) {
  JsonDocument doc;
  if (deserializeJson(doc, json, len) || !doc.is<JsonArrayConst>()) return -1;
  int n = 0;
  for (JsonObjectConst e : doc.as<JsonArrayConst>()) {
    const char* cs = e["callsign"];
    if (!cs) continue;
    JsonArrayConst ports = e["_airports"];
    if (ports.size() >= 2) cache.put(cs, ports[0]["iata"], ports[ports.size() - 1]["iata"]);
    else cache.put(cs, "", "");
    n++;
  }
  return n;
}
