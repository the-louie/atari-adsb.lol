// Persistent configuration in NVS. Safe to call from both tasks.
#pragma once
#include <Arduino.h>

struct Centre {
  int32_t lat6;       // latitude * 1e6
  int32_t lon6;       // longitude * 1e6
  uint16_t rangeDam;  // decametres (v1)
  uint16_t areaKm;    // v2: radius to track (CMD_SETAREA); 0 = v1 mode
};

// Stockholm, 200 km: matches dist/STHLM.MAP.
constexpr Centre kDefaultCentre = {59329300, 18068600, 20000, 0};
constexpr uint16_t kMaxRangeDam = 20000;

void settingsBegin();
Centre settingsCentre();
void settingsSetCentre(const Centre& c);
bool settingsCreds(String& ssid, String& pass);  // false if none stored
void settingsSetCreds(const String& ssid, const String& pass);
void settingsForgetCreds();
