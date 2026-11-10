#pragma once
#include "obd/obd_types.h"

// База параметров OBD (заполняется из data/b48_pid_data.h)
extern OBDParameter dbParams[];
extern const uint16_t totalParams;

void initObdDatabase();
OBDParameter *findParamByPid(uint16_t pid);
inline bool paramHasValue(const OBDParameter &p) { return p.value > -200.0f; }
float paramDisplayValue(const OBDParameter &param); // с учётом gauge/атмосферы
uint8_t getDataLength(DataType dt);
float executeConversionFormula(int32_t raw, const OBDParameter *param);
uint8_t hexToByte(char high, char low);
