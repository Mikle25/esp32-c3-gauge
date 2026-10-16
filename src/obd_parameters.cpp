#include "obd_parameters.h"

// 1. БАЗА ДАННЫХ ВСЕХ ФИЗИЧЕСКИХ ДАТЧИКОВ (СКЛАД)
OBDParameter dbParams[] = {
    {"COOLANT", "4300", 1, -999.0, calcTemperature, true},
    {"OIL TEMP", "4402", 2, -999.0, calcTemperature, true},
    {"SPEED", "0D", 1, -999.0, calcSpeed, false},
    {"RPM", "0C", 2, -999.0, calcRPM, false},
    {"C1", "4B23", 1, -999.0, calcRaw, false},
    {"C2", "4B24", 1, -999.0, calcRaw, false},
    {"C3", "4B25", 1, -999.0, calcRaw, false},
    {"C4", "4B30", 1, -999.0, calcRaw, false},
    {"", "586A", 1, -999.0, calcBatteryVoltage, true}};
const uint8_t totalParams = sizeof(dbParams) / sizeof(OBDParameter);

// 2. ДИНАМИЧЕСКИЙ КОНФИГУРАТОР СТРАНИЦ
DisplayPage displayPages[] = {
    {"SPEED/RPM", 2, {&dbParams[2], &dbParams[3], nullptr, nullptr}},
    {"ENGINE TEMPS", 2, {&dbParams[0], &dbParams[1], nullptr, nullptr}},
    {"MISFIRE", 4, {&dbParams[4], &dbParams[5], &dbParams[6], &dbParams[7]}},
    {"BATTERY V", 1, {&dbParams[8], nullptr, nullptr, nullptr}}};
const uint8_t totalPages = sizeof(displayPages) / sizeof(DisplayPage);

// Автоматическая сборка динамического запроса
String buildCurrentPageMultiPid()
{
  DisplayPage page = displayPages[currentPage];
  if (page.params[0]->pidRequest == "0C" || page.params[0]->pidRequest == "0D")
  {
    String req = "01";
    for (uint8_t i = 0; i < page.paramCount; i++)
      req += page.params[i]->pidRequest;
    return req;
  }
  else
  {
    String req = "22";
    for (uint8_t i = 0; i < page.paramCount; i++)
      req += page.params[i]->pidRequest;
    return req;
  }
}

// УНИВЕРСАЛЬНЫЙ ДИНАМИЧЕСКИЙ МУЛЬТИ-ПАРСЕР С РАЗДЕЛЬНЫМ СГЛАЖИВАНИЕМ
void parseVLinkerResponse(String line)
{
  Serial.printf("\n[RAW CAN ОТВЕТ]: '%s'\n", line.c_str());
  DisplayPage page = displayPages[currentPage];
  String serviceMarker = (page.params[0]->pidRequest == "0C" || page.params[0]->pidRequest == "0D") ? "41" : "62";

  int startIdx = line.indexOf(serviceMarker);
  if (startIdx == -1)
    return;

  int currentPos = startIdx + serviceMarker.length();
  bool updated = false;

  for (uint8_t i = 0; i < page.paramCount; i++)
  {
    OBDParameter *param = page.params[i];
    if (line.substring(currentPos).startsWith(param->pidRequest))
    {
      currentPos += param->pidRequest.length();
      if (line.length() >= (currentPos + (param->dataLength * 2)))
      {
        uint16_t rawValue = 0;
        if (param->dataLength == 2)
        {
          uint8_t b1 = hexToByte(line[currentPos], line[currentPos + 1]);
          uint8_t b2 = hexToByte(line[currentPos + 2], line[currentPos + 3]);
          rawValue = ((uint16_t)b1 << 8) | b2;
        }
        else if (param->dataLength == 1)
        {
          rawValue = hexToByte(line[currentPos], line[currentPos + 1]);
        }
        currentPos += (param->dataLength * 2);

        // === НАЧАЛО ИНТЕГРАЦИИ МОДИФИЦИРОВАННОГО ФИЛЬТРА ===
        float newVal = param->calculate(rawValue);

        if (param->smoothFilter)
        {
          param->value = (param->value < -200.0f)
                             ? newVal
                             : (0.8f * param->value + 0.2f * newVal);
        }
        else
        {
          param->value = newVal;
        }
        // === КОНЕЦ ИНТЕГРАЦИИ МОДИФИЦИРОВАННОГО ФИЛЬТРА ===

        Serial.printf("   └─> [ДИНАМИЧЕСКИЙ ПАРСЕР]: Найдено %s = %.1f\n", param->label.c_str(), param->value);
        updated = true;
      }
    }
  }
  if (updated)
  {
    updateDisplay();
  }
}
