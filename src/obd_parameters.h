#pragma once
#include <Arduino.h>

enum DataType
{
    DT_BITFIELD,
    DT_UNSIGNED_CHAR,
    DT_SIGNED_CHAR,
    DT_UNSIGNED_INT,
    DT_SIGNED_INT,
    DT_UNSIGNED_LONG,
    DT_SIGNED_LONG
};

struct OBDParameter
{
    uint16_t pid;
    const char *label;
    const char *units;
    DataType dataType;
    float multiply;
    float divide;
    float add;
    float value;
    bool smoothFilter;
    uint8_t decimals;
    uint8_t service;
};

struct DisplayPage
{
    String label;
    uint16_t paramPids[4];
};

extern OBDParameter dbParams[];
extern const uint16_t totalParams;
extern DisplayPage displayPages[];
extern const uint8_t totalPages;
extern volatile uint8_t currentPage;

void initObdDatabase();
OBDParameter *findParamByPid(uint16_t pid);
void parseVLinkerResponse(String line);
uint8_t hexToByte(char high, char low);
void updateDisplay();

static inline uint8_t pageParamCount(const DisplayPage &p)
{
    uint8_t n = 0;
    while (n < 4 && p.paramPids[n] != 0x0000)
        n++;
    return n;
}

void resetPollQueue();
bool sendNextPollGroup();
void clearPageValues(uint8_t pageIdx);

// === ДОБАВЛЕНО: проверка, ждём ли мы ответ на PID-запрос.
// Нужно в main.cpp, чтобы не отправлять 3E00, пока идёт ожидание,
// иначе sendCommandAndWait сбросит commandReady и «съест» PID-ответ. ===
bool isAwaitingPollResponse();
// ==========================================================================