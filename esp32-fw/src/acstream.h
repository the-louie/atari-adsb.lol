// Reads an adsb.lol response one aircraft object at a time, so a response
// of any size never has to fit in memory. Templated on the reader so the
// firmware (Arduino Stream) and the host test (a file) share it.
//
// R must provide int peek() and int read() that wait for data and return -1
// at the end or on timeout, and size_t readBytes(char*, size_t) (ArduinoJson
// reads through it).
#pragma once
#include <ArduinoJson.h>

template <class R>
bool acFind(R& r, const char* target) {
  const char* t = target;
  int c;
  while (*t && (c = r.read()) >= 0) {
    if (c == *t) t++;
    else t = target + (c == *target);
  }
  return !*t;
}

// Calls fn(JsonObjectConst) for every element of the response's "ac" array,
// filtered to the fields in `filter`. Returns how many, or -1 without "ac".
// Tolerates whitespace and newlines between elements, and an empty array.
template <class R, class Fn>
int acForEach(R& r, const JsonDocument& filter, Fn fn) {
  if (!acFind(r, "\"ac\"") || !acFind(r, "[")) return -1;
  JsonDocument doc;
  int n = 0;
  for (;;) {
    int c;
    while ((c = r.peek()) == ' ' || c == '\n' || c == '\r' || c == '\t') r.read();
    if (c != '{') break;
    if (deserializeJson(doc, r, DeserializationOption::Filter(filter))) break;
    fn(doc.as<JsonObjectConst>());
    n++;
    while ((c = r.read()) >= 0 && c != ',' && c != ']') {
    }
    if (c != ',') break;
  }
  return n;
}
