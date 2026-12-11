// Background task: polls adsb.lol and builds AIRCRAFT frames.
#pragma once
#include <Arduino.h>

void feedBegin();
void feedPause(bool paused);  // while a WiFi scan runs
void feedKick();              // fetch now, e.g. after the centre moved
bool feedOk();                // last fetch succeeded
// The last fetch's error for the Atari ("ERR: 21 ..."), "" when it worked:
// repeated after CONFIG, since the first STATUS may have come before it listened
String feedError();
// Copies the newest AIRCRAFT frame into buf (kMaxFrame bytes), once per fetch.
bool feedTake(uint8_t* buf, size_t& len);
// v2: the newest area update (every aircraft found), once per fetch.
class TrackSet;
bool feedTake2(TrackSet& out, uint16_t& update, uint16_t& age);
// A status line for the Atari, set when the feed fails or recovers.
bool feedTakeStatus(String& msg);
// CMD_ROUTE: look a flight's route up; the answer comes from feedTakeRoute.
struct Route;
void feedRoute(const char* callsign, int32_t lat6, int32_t lon6);
bool feedTakeRoute(Route& r);
// CMD_FILTER: from the next update on, only aircraft from or to this IATA
// airport ("" for every aircraft)
void feedFilter(const char* code);
