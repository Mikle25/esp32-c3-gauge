#pragma once
#include <Arduino.h>

enum DataType {
    DT_BITFIELD,
    DT_UNSIGNED_CHAR,
    DT_SIGNED_CHAR,
    DT_UNSIGNED_INT,
    DT_SIGNED_INT,
    DT_UNSIGNED_LONG,
    DT_SIGNED_LONG
};

struct OBDParameter {
    uint16_t pid;
    const char* label;
    const char* units;
    DataType dataType;
    float    multiply;
    float    divide;
    float    add;
    float    value;
    bool     smoothFilter;
    uint8_t  decimals;
    uint8_t  service;
};

struct DisplayPage {
    String label;                    
    uint8_t paramCount;              
    uint16_t paramPids[4]; // ИСПРАВЛЕНО: Храним только PID параметров, а не указатели
};

extern OBDParameter dbParams[];
extern const uint16_t totalParams;
extern DisplayPage displayPages[];
extern const uint8_t totalPages;
extern volatile uint8_t currentPage;

void initObdDatabase();
OBDParameter* findParamByPid(uint16_t pid);
void parseVLinkerResponse(String line);
uint8_t hexToByte(char high, char low);
String buildCurrentPageMultiPid();
void updateDisplay();
