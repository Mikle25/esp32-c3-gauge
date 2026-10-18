#pragma once
#include <Arduino.h>

struct OBDParameter {
  String   label;
  String   pidRequest;
  uint8_t  dataLength;
  float    value;
  float  (*calculate)(uint16_t);
  bool     smoothFilter;
  uint8_t  decimals;   // 0 = целое, 1 = один знак после запятой
  uint8_t  service;    // 0x01 = OBD-II, 0x22 = UDS
};

inline float calcTemperature(uint16_t raw) { return (raw * 0.75f) - 48.0f; }
inline float calcRPM(uint16_t raw)         { return raw * 0.25f; } 
inline float calcSpeed(uint16_t raw)       { return raw * 1.0f; }  
inline float calcRaw(uint16_t raw)         { return (float)raw; }
inline float calcBatteryVoltage(uint16_t raw) { return raw / 1000.0f; }
inline float calcBoostPressure(uint16_t raw) { return raw * 20.0f / 256.0f; }

extern OBDParameter dbParams[];
extern const uint8_t totalParams;

struct DisplayPage {
  String label;                    
  uint8_t paramCount;              
  OBDParameter* params[4]; // Исправлено: явный массив указателей до 4 штук
};

extern DisplayPage displayPages[];
extern const uint8_t totalPages;
extern volatile uint8_t currentPage;

void parseVLinkerResponse(String line);
uint8_t hexToByte(char high, char low);
String buildCurrentPageMultiPid();

void updateDisplay();
