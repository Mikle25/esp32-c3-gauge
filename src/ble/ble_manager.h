#pragma once
#include <Arduino.h>
#include "BLEDevice.h"

void initBLEScanner();
void restartScan();
bool isScanComplete();
bool startBLEConnect();
bool isConnectComplete();
bool processConnectAttempts();
bool getConnectResult();
bool initVLinkerAdapter();
bool sendCommandAndWait(const String& cmd, int timeoutMs = 1500);

extern volatile boolean doConnect;
extern volatile boolean connected;
extern String lastVLinkerLine;
extern volatile bool commandReady;

bool pRemoteCharacteristicWrite(const uint8_t *data, size_t len);