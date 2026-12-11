#include "net.h"

#include <WiFi.h>

#include "settings.h"

static constexpr uint32_t kAttemptMs = 20000;

static volatile uint8_t lastReason;
static bool attempting;
static bool haveStored;  // cached: NVS reads take a lock
static uint32_t attemptStart;
static String tryS, tryP;

static void onEvent(WiFiEvent_t ev, WiFiEventInfo_t info) {
  if (ev == ARDUINO_EVENT_WIFI_STA_DISCONNECTED)
    lastReason = info.wifi_sta_disconnected.reason;
}

static void joinStored() {
  String s, p;
  haveStored = settingsCreds(s, p);
  if (haveStored) WiFi.begin(s.c_str(), p.c_str());
}

void netBegin() {
  WiFi.persistent(false);  // credentials live in our own NVS namespace
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.onEvent(onEvent);
  joinStored();
}

void netConnect(const String& ssid, const String& pass) {
  WiFi.disconnect();
  lastReason = 0;
  tryS = ssid;
  tryP = pass;
  attempting = true;
  attemptStart = millis();
  WiFi.begin(ssid.c_str(), pass.length() ? pass.c_str() : nullptr);
}

bool netAttempting() { return attempting; }

bool netLoop(WifiStatus& result, String& detail) {
  if (!attempting) return false;
  uint8_t r = lastReason;
  // The SSID check skips a stale "connected" left over from the old network.
  if (WiFi.status() == WL_CONNECTED && WiFi.SSID() == tryS) {
    // Stored only now, so a failed attempt never replaces a working network.
    settingsSetCreds(tryS, tryP);
    haveStored = true;
    result = WIFI_OK;
    detail = "Connected to " + tryS;
  } else if (r == WIFI_REASON_AUTH_FAIL || r == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
             r == WIFI_REASON_HANDSHAKE_TIMEOUT || r == WIFI_REASON_AUTH_EXPIRE) {
    result = WIFI_BAD_PASSWORD;
    detail = "Wrong password";
  } else if (r == WIFI_REASON_NO_AP_FOUND) {
    result = WIFI_NOT_FOUND;
    detail = "Network not found";
  } else if (millis() - attemptStart > kAttemptMs) {
    result = WIFI_TIMEOUT;
    detail = "No answer from network";
  } else {
    return false;
  }
  attempting = false;
  if (result != WIFI_OK) {
    WiFi.disconnect();
    joinStored();
  }
  tryP = "";
  return true;
}

int netScan(ScanEntry* out, int max) {
  int n = WiFi.scanNetworks(false, false);
  if (n <= 0) {
    WiFi.scanDelete();
    return 0;
  }
  int count = 0;
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i);
    if (s.isEmpty() || s.length() > 32) continue;  // hidden networks
    int8_t rssi = WiFi.RSSI(i);
    int found = -1;
    for (int j = 0; j < count; j++)
      if (s == out[j].ssid) found = j;
    if (found >= 0) {
      if (rssi > out[found].rssi) out[found].rssi = rssi;
      continue;
    }
    if (count == max) continue;
    wifi_auth_mode_t auth = WiFi.encryptionType(i);
    ScanEntry& e = out[count++];
    e.rssi = rssi;
    e.flags = auth != WIFI_AUTH_OPEN ? 1 : 0;
    if (auth == WIFI_AUTH_WPA3_PSK || auth == WIFI_AUTH_WPA2_ENTERPRISE ||
        auth == WIFI_AUTH_WAPI_PSK)
      e.flags |= 2;
    strlcpy(e.ssid, s.c_str(), sizeof e.ssid);
  }
  WiFi.scanDelete();
  // Insertion sort: at most 32 entries.
  for (int i = 1; i < count; i++)
    for (int j = i; j > 0 && out[j].rssi > out[j - 1].rssi; j--) {
      ScanEntry t = out[j];
      out[j] = out[j - 1];
      out[j - 1] = t;
    }
  return count;
}

void netForget() {
  attempting = false;
  settingsForgetCreds();
  haveStored = false;
  WiFi.disconnect();
}

NetState netState() {
  if (WiFi.status() == WL_CONNECTED) return NetState::Online;
  return attempting || haveStored ? NetState::Connecting : NetState::NoWifi;
}

uint32_t netIp() {
  if (WiFi.status() != WL_CONNECTED) return 0;
  IPAddress ip = WiFi.localIP();
  return (uint32_t)ip[0] << 24 | (uint32_t)ip[1] << 16 | (uint32_t)ip[2] << 8 | ip[3];
}

String netSsid() {
  if (WiFi.status() == WL_CONNECTED) return WiFi.SSID();
  String s, p;
  settingsCreds(s, p);
  return s;
}
