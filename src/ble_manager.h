#pragma once
#include <Arduino.h>
#include "BLEDevice.h"

enum DeviceState {
    STATE_SCANNING,
    STATE_CONNECTING,
    STATE_INIT,
    STATE_ACTIVE,
    STATE_WAIT_RESCAN
};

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

extern volatile boolean doConnect;
extern volatile boolean connected;
extern String lastVLinkerLine;
extern volatile bool commandReady;

bool pRemoteCharacteristicWrite(const uint8_t *data, size_t len);