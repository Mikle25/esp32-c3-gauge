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
    bool gauge; // заполняется из data/gauge_pids.h
};
