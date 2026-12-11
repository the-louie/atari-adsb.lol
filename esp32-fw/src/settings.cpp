#include "settings.h"

#include <Preferences.h>

static Preferences prefs;
static SemaphoreHandle_t lock;
static Centre centre;

struct Guard {
  Guard() { xSemaphoreTake(lock, portMAX_DELAY); }
  ~Guard() { xSemaphoreGive(lock); }
};

void settingsBegin() {
  lock = xSemaphoreCreateMutex();
  prefs.begin("adsb", false);
  centre.lat6 = prefs.getInt("lat6", kDefaultCentre.lat6);
  centre.lon6 = prefs.getInt("lon6", kDefaultCentre.lon6);
  centre.rangeDam = prefs.getUShort("range", kDefaultCentre.rangeDam);
  centre.areaKm = prefs.getUShort("area", 0);
}

Centre settingsCentre() {
  Guard g;
  return centre;
}

void settingsSetCentre(const Centre& c) {
  Guard g;
  centre = c;
  prefs.putInt("lat6", c.lat6);
  prefs.putInt("lon6", c.lon6);
  prefs.putUShort("range", c.rangeDam);
  prefs.putUShort("area", c.areaKm);
}

bool settingsCreds(String& ssid, String& pass) {
  Guard g;
  ssid = prefs.getString("ssid", "");
  pass = prefs.getString("pass", "");
  return ssid.length() > 0;
}

void settingsSetCreds(const String& ssid, const String& pass) {
  Guard g;
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
}

void settingsForgetCreds() {
  Guard g;
  prefs.remove("ssid");
  prefs.remove("pass");
}
