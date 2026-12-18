#pragma once
#include <Arduino.h>

// Две сохранённые сети Wi-Fi (например iPhone и дом) в NVS: переживают обновление прошивки,
// в код и на GitHub не попадают.
constexpr uint8_t WIFI_SLOTS = 2;

bool wifiLoad(uint8_t slot, String &ssid, String &pass); // false — слот пуст
bool wifiSave(uint8_t slot, const char *ssid, const char *pass);
void wifiSeed(); // записать сети из include/config/wifi_secrets.h в пустые слоты

// Ключ устройства для админки (SYNC), хранится там же в NVS. Пусто — не задан.
String deviceKey();
bool saveDeviceKey(const char *key);
