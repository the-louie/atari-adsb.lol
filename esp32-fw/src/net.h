// WiFi: stored-network reconnect, Atari-driven scan and connect attempts.
#pragma once
#include <Arduino.h>

enum class NetState : uint8_t { NoWifi, Connecting, Online };

enum WifiStatus : uint8_t {
  WIFI_OK = 0,
  WIFI_BAD_PASSWORD = 1,
  WIFI_NOT_FOUND = 2,
  WIFI_TIMEOUT = 3,
  WIFI_OTHER = 4,
};

struct ScanEntry {
  int8_t rssi;
  uint8_t flags;  // bit0 encrypted, bit1 WPA3/unsupported auth
  char ssid[33];
};

void netBegin();
// Advances a pending connect attempt. Returns true once, when it settles.
bool netLoop(WifiStatus& result, String& detail);
void netConnect(const String& ssid, const String& pass);
bool netAttempting();
// Blocking, about 2-4 s. Sorted by RSSI, best first, one entry per SSID.
int netScan(ScanEntry* out, int max);
void netForget();
NetState netState();
uint32_t netIp();  // a.b.c.d packed big-endian
String netSsid();
