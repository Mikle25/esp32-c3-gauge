#include "update/wifi_store.h"
#include <Preferences.h>

// Файла нет в git (репозиторий публичный), поэтому в релизах с GitHub паролей нет.
#if __has_include("config/wifi_secrets.h")
#include "config/wifi_secrets.h"
#endif

bool wifiLoad(uint8_t slot, String &ssid, String &pass)
{
  Preferences prefs;
  if (slot >= WIFI_SLOTS || !prefs.begin("wifi", true))
    return false;
  ssid = prefs.getString(slot ? "ssid2" : "ssid1", "");
  pass = prefs.getString(slot ? "pass2" : "pass1", "");
  return ssid.length() > 0;
}

bool wifiSave(uint8_t slot, const char *ssid, const char *pass)
{
  Preferences prefs;
  if (slot >= WIFI_SLOTS || !prefs.begin("wifi", false))
    return false;
  bool ok = prefs.putString(slot ? "ssid2" : "ssid1", ssid) > 0;
  prefs.putString(slot ? "pass2" : "pass1", pass); // пустой пароль — открытая сеть
  return ok;
}

void wifiSeed()
{
#ifdef WIFI1_SSID
  String ssid, pass;
  if (!wifiLoad(0, ssid, pass)) // сохранённое через консоль не перетираем
    wifiSave(0, WIFI1_SSID, WIFI1_PASS);
#endif
#ifdef WIFI2_SSID
  String ssid2, pass2;
  if (!wifiLoad(1, ssid2, pass2))
    wifiSave(1, WIFI2_SSID, WIFI2_PASS);
#endif
#ifdef DEVICE_KEY
  if (deviceKey() != DEVICE_KEY) // ключ из локального файла главнее; одинаковый не пишем (износ флеша)
    saveDeviceKey(DEVICE_KEY);
#endif
}

String deviceKey()
{
  Preferences prefs;
  return prefs.begin("cloud", true) ? prefs.getString("key", "") : String();
}

bool saveDeviceKey(const char *key)
{
  Preferences prefs;
  return prefs.begin("cloud", false) && prefs.putString("key", key) > 0;
}
