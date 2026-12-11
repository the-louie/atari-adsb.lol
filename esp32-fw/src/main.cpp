// ESP32 side of the Mega STE ADS-B radar: fetches adsb.lol over WiFi and
// talks to the Atari over RS-232 (UART2 through a MAX3232). The Atari also
// drives WiFi setup with the CMD_* frames. See PROTOCOL.md.
#include <Arduino.h>
#include <WiFi.h>

#include "area.h"
#include "feed.h"
#include "net.h"
#include "proto.h"
#include "route.h"
#include "baud.h"
#include "mapstore.h"

#include <LittleFS.h>
#include "settings.h"

using namespace proto;

static HardwareSerial& atari = Serial2;
static constexpr int kRxPin = 16, kTxPin = 17;
static constexpr uint32_t kBaud = BaudGuard::kDefault;
static BaudGuard baud;
static MapIndex maps;
static constexpr size_t kMaxText = 64;

static Parser rx;
static uint8_t tx[kMaxFrame];
static NetState lastNet = NetState::NoWifi;

static void send(Writer& w) { atari.write(tx, w.finish()); }

static void text(Writer& w, const String& s) {
  w.bytes(s.c_str(), std::min((size_t)s.length(), kMaxText));
}

static void sendStatus(const String& s) {
  Writer w(tx, proto::STATUS);
  text(w, s);
  send(w);
}

static void sendHello() {
  Centre c = settingsCentre();
  Writer w(tx, HELLO);
  w.i32(c.lat6);
  w.i32(c.lon6);
  w.u16(c.rangeDam);
  send(w);
}

static void sendConfig() {
  static const uint8_t kState[] = {0, 1, 2};  // NoWifi, Connecting, Online
  NetState ns = netState();
  Centre c = settingsCentre();
  String ssid = netSsid();
  Writer w(tx, CONFIG);
  w.u8(ns == NetState::Online && !feedOk() ? 3 : kState[(int)ns]);
  w.i32(c.lat6);
  w.i32(c.lon6);
  w.u16(c.rangeDam);
  w.u32(netIp());
  w.u8(std::min((size_t)ssid.length(), (size_t)32));
  w.bytes(ssid.c_str(), std::min((size_t)ssid.length(), (size_t)32));
  w.u16(c.areaKm);   // v2 trailer: the area being tracked, 0 in v1 mode
  send(w);
}

static void sendWifiResult(uint8_t status, const String& detail) {
  Writer w(tx, WIFI_RESULT);
  w.u8(status);
  w.u32(status == WIFI_OK ? netIp() : 0);
  text(w, detail);
  send(w);
}

static void sendScan() {
  static ScanEntry nets[32];
  feedPause(true);
  int n = netScan(nets, 32);
  feedPause(false);
  Writer w(tx, SCAN_RESULT);
  w.u8(n);
  for (int i = 0; i < n; i++) {
    size_t len = strlen(nets[i].ssid);
    w.i8(nets[i].rssi);
    w.u8(nets[i].flags);
    w.u8(len);
    w.bytes(nets[i].ssid, len);
  }
  send(w);
}

static void cmdConnect(const uint8_t* p, size_t len) {
  if (netAttempting()) sendWifiResult(WIFI_OTHER, "Cancelled by a new request");
  size_t sl = len ? p[0] : 0;
  size_t pl = len >= sl + 2 ? p[1 + sl] : 0;
  if (sl < 1 || sl > 32 || len < sl + 2 || pl > 63 || len < sl + 2 + pl) {
    sendWifiResult(WIFI_OTHER, "Malformed connect request");
    return;
  }
  if (pl > 0 && pl < 8) {
    sendWifiResult(WIFI_BAD_PASSWORD, "Password must be 8-63 characters");
    return;
  }
  String ssid((const char*)p + 1, sl), pass((const char*)p + sl + 2, pl);
  Serial.println("connect: " + ssid);
  netConnect(ssid, pass);
}

static void cmdSetCenter(const uint8_t* p, size_t len) {
  Centre c;
  if (len >= 10) {
    c.lat6 = (int32_t)rd32(p);
    c.lon6 = (int32_t)rd32(p + 4);
    c.rangeDam = rd16(p + 8);
    c.areaKm = 0;   // a v1 client: back to one AIRCRAFT frame per update
  }
  if (len < 10 || c.lat6 < -90000000 || c.lat6 > 90000000 || c.lon6 < -180000000 ||
      c.lon6 > 180000000 || c.rangeDam < 1 || c.rangeDam > kMaxRangeDam) {
    sendStatus("ERR: 40 Centre rejected: out of range");
  } else {
    settingsSetCentre(c);
    feedKick();
  }
  sendConfig();
}

static void cmdSetArea(const uint8_t* p, size_t len) {
  Centre c = settingsCentre();
  if (len >= 10) {
    c.lat6 = (int32_t)rd32(p);
    c.lon6 = (int32_t)rd32(p + 4);
    c.areaKm = rd16(p + 8);
  }
  if (len < 10 || c.lat6 < -90000000 || c.lat6 > 90000000 || c.lon6 < -180000000 ||
      c.lon6 > 180000000 || c.areaKm < 10 || c.areaKm > 1000) {
    sendStatus("ERR: 41 Area rejected: out of range");
  } else {
    settingsSetCentre(c);
    feedKick();
  }
  sendConfig();
}

static void cmdRoute(const uint8_t* p, size_t len) {
  if (len < 16) {
    sendStatus("ERR: 42 Route request malformed");
    return;
  }
  char cs[9];
  memcpy(cs, p, 8);
  int n = 8;
  while (n && cs[n - 1] == ' ') n--;
  cs[n] = 0;
  feedRoute(cs, (int32_t)rd32(p + 8), (int32_t)rd32(p + 12));
}

static void cmdFilter(const uint8_t* p, size_t len) {
  if (len < 4) {
    sendStatus("ERR: 43 Filter request malformed");
    return;
  }
  char code[5], msg[32];
  memcpy(code, p, 4);
  int n = 4;
  while (n && code[n - 1] == ' ') n--;
  code[n] = 0;
  feedFilter(code);
  feedKick();   // the filtered traffic now, not at the next poll
  if (n) snprintf(msg, sizeof msg, "Showing %s only", code);
  else snprintf(msg, sizeof msg, "Showing all aircraft");
  sendStatus(msg);
}

// CMD_SETBAUD: answer at the old rate, then switch; BaudGuard brings the
// link back to 19200 if the Atari does not follow
static void cmdSetBaud(const uint8_t* p, size_t len) {
  uint32_t want = len >= 4 ? rd32(p) : 0, got = BaudGuard::accept(want);
  Writer w(tx, BAUD);
  w.u32(got);
  send(w);
  if (!got || got == baud.rate()) return;
  atari.flush();   // the answer leaves at the old rate
  atari.updateBaudRate(got);
  baud.switched(got, millis(), rx.skipped());
  Serial.printf("link: %u baud\n", (unsigned)got);
}

// The map store: every .MAP on LittleFS (the spiffs partition), with its
// CRC-32, listed once at start
static void mapsBegin() {
  if (!LittleFS.begin(false)) {
    Serial.println("maps: no LittleFS (pio run -t uploadfs puts data/ there)");
    return;
  }
  File root = LittleFS.open("/");
  uint8_t* chunk = new uint8_t[4096];
  for (File f = root.openNextFile(); f; f = root.openNextFile()) {
    String n = f.name();
    if (f.isDirectory() || !(n.endsWith(".MAP") || n.endsWith(".map"))) continue;
    MapEntry e;
    snprintf(e.path, sizeof e.path, "/%s", n.c_str());
    e.size = f.size();
    size_t got;
    while ((got = f.read(chunk, 4096)) > 0) e.crc = crc32Update(e.crc, chunk, got);
    size_t tail = e.size < 64 ? e.size : 64;
    f.seek(e.size - tail);
    f.read(chunk, tail);
    if (!mapTrailerName(chunk, tail, e.name)) snprintf(e.name, sizeof e.name, "%s", n.c_str());
    maps.add(e);
  }
  delete[] chunk;
  maps.sort();
  Serial.printf("maps: %d on LittleFS\n", maps.count());
}

static void cmdGetMap(const uint8_t* p, size_t len) {
  static uint8_t* window = new uint8_t[kMapWindow];
  const MapEntry* e = len >= 8 ? maps.get(rd16(p)) : nullptr;
  uint32_t off = len >= 8 ? rd32(p + 2) : 0, n = len >= 8 ? rd16(p + 6) : 0;
  File f;
  if (!e || off >= e->size || !(f = LittleFS.open(e->path, "r"))) {
    sendStatus("ERR: 45 Map not found");
    return;
  }
  if (n > kMapWindow) n = kMapWindow;
  if (n > e->size - off) n = e->size - off;
  f.seek(off);
  n = f.read(window, n);
  f.close();
  mapWindowFrames(tx, rd16(p), off, window, n, [](const uint8_t* fr, size_t k) { atari.write(fr, k); });
}

static void sendRoute(const Route& r) {
  Writer w(tx, ROUTE);
  w.padded(r.callsign, 8);
  w.padded(r.from, 4);
  w.padded(r.to, 4);
  w.u8((r.from[0] && r.to[0] ? 1 : 0) | (r.plausible ? 2 : 0));
  w.i32(r.fromLat6);
  w.i32(r.fromLon6);
  w.i32(r.toLat6);
  w.i32(r.toLon6);
  send(w);
}

static void handle(uint8_t type, const uint8_t* p, size_t len) {
  Serial.printf("cmd 0x%02X len %u\n", type, (unsigned)len);
  switch (type) {
    case CMD_HELLO:
    case CMD_GETCONFIG: {
      sendConfig();
      String e = feedError();   // why the feed is failing, in case it went out unheard
      if (e.length()) sendStatus(e);
      break;
    }
    case CMD_SCAN:
      sendScan();
      break;
    case CMD_CONNECT:
      cmdConnect(p, len);
      break;
    case CMD_SETCENTER:
      cmdSetCenter(p, len);
      break;
    case CMD_SETAREA:
      cmdSetArea(p, len);
      break;
    case CMD_ROUTE:
      cmdRoute(p, len);
      break;
    case CMD_FILTER:
      cmdFilter(p, len);
      break;
    case CMD_SETBAUD:
      cmdSetBaud(p, len);
      break;
    case CMD_MAPLIST:
      atari.write(tx, maps.buildList(tx, len >= 2 ? rd16(p) : 0));
      break;
    case CMD_GETMAP:
      cmdGetMap(p, len);
      break;
    case CMD_FORGET:
      netForget();
      sendConfig();
      break;
    default:
      char msg[32];
      snprintf(msg, sizeof msg, "ERR: 44 Unknown command 0x%02X", type);
      sendStatus(msg);
  }
}

static void drain() {
  while (rx.next()) {
    baud.frame(rx.skipped());
    handle(rx.type(), rx.payload(), rx.payloadLen());
    rx.consume();
  }
}

void setup() {
  Serial.begin(115200);
  settingsBegin();
  mapsBegin();
  atari.setRxBufferSize(1024);
  atari.begin(kBaud, SERIAL_8N1, kRxPin, kTxPin);
  netBegin();
  feedBegin();
  lastNet = netState();
  Serial.println("atari-adsb esp32 up");
  sendHello();
}

void loop() {
  uint32_t now = millis();
  while (atari.available()) {
    rx.feed(atari.read(), now);
    drain();
  }
  rx.poll(now);
  drain();
  if (baud.poll(now, rx.skipped())) {
    atari.updateBaudRate(BaudGuard::kDefault);
    Serial.println("link: back to 19200 baud");
  }

  WifiStatus st;
  String detail;
  if (netLoop(st, detail)) sendWifiResult(st, detail);

  NetState ns = netState();
  if (ns != lastNet) {
    if (ns == NetState::Online) {
      sendStatus("Online: " + netSsid() + " " + WiFi.localIP().toString());
      sendHello();
      feedKick();
    } else if (lastNet == NetState::Online) {
      sendStatus("ERR: 30 WiFi lost, reconnecting");
    }
    lastNet = ns;
  }

  size_t n;
  if (feedTake(tx, n)) atari.write(tx, n);
  // v2: an update's parts go out back to back (about 1 s each at 19200)
  static TrackSet out;
  uint16_t update, age;
  if (feedTake2(out, update, age))
    for (int part = 0; part < out.parts(); part++) atari.write(tx, out.buildPart(tx, part, update, age));
  String msg;
  if (feedTakeStatus(msg)) sendStatus(msg);
  Route route;
  if (feedTakeRoute(route)) sendRoute(route);
  delay(2);
}
