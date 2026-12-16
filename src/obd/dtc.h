#pragma once
#include <Arduino.h>

constexpr uint8_t MAX_DTCS = 20;

struct DTC
{
    uint32_t code;  // 3 байта, например 0x2A8200 → показываем "2A82"
    uint8_t status; // bit0 = testFailed, bit3 = confirmed
};

extern DTC dtcList[MAX_DTCS];
extern uint8_t dtcCount;
extern bool dtcScanDone;
extern bool dtcScanActive;
extern uint32_t dtcScanStartMs;

bool requestDTCs();                         // отправляет "1902FF"
void clearDTCs();
void parseDTCResponse(const char *line);    // разбор "5902..."
void checkDtcTimeout();                     // вызывать из loop() в STATE_ACTIVE
