#pragma once
#include <Arduino.h>
#include "BLEDevice.h"

// Инициализация интерфейсов
void initBLEScanner();
bool startBLEConnect();
bool initVLinkerAdapter();
bool sendCommandAndWait(const String& cmd, int timeoutMs = 1500);
uint8_t hexToByte(char high, char low);

// ИСПРАВЛЕНО: Корректное внешнее объявление глобальных флагов BLE
extern volatile boolean doConnect;
extern volatile boolean connected;
extern String lastVLinkerLine;
