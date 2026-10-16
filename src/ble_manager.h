#pragma once
#include <Arduino.h>
#include "BLEDevice.h"

// Состояния конечного автомата устройства
enum DeviceState {
    STATE_SCANNING,
    STATE_CONNECTING,
    STATE_INIT,
    STATE_ACTIVE,
    STATE_WAIT_RESCAN
};

// Инициализация интерфейсов
void initBLEScanner();
void restartScan();
bool isScanComplete();
bool startBLEConnect();
bool isConnectComplete();
bool processConnectAttempts();
bool getConnectResult();
bool initVLinkerAdapter();
bool sendCommandAndWait(const String& cmd, int timeoutMs = 1500);
uint8_t hexToByte(char high, char low);

// ИСПРАВЛЕНО: Корректное внешнее объявление глобальных флагов BLE
extern volatile boolean doConnect;
extern volatile boolean connected;
extern String lastVLinkerLine;
