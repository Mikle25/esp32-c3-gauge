#include "obd_parameters.h"

// 1. БАЗА ДАННЫХ ВСЕХ ФИЗИЧЕСКИХ ДАТЧИКОВ (СКЛАД)
OBDParameter dbParams[] = {
    {"COOLANT", "4300", 1, -999.0, calcTemperature, true, 0, 0x22},
    {"OIL TEMP", "4402", 2, -999.0, calcTemperature, true, 0, 0x22},
    {"SPEED", "0D", 1, -999.0, calcSpeed, false, 0, 0x01},
    {"RPM", "0C", 2, -999.0, calcRPM, false, 0, 0x01},
    {"BATTERY", "42", 2, -999.0, calcBatteryVoltage, true, 1, 0x01},
    {"IAT", "580F", 1, -999.0, calcTemperature, true, 0, 0x22},
    {"TRANS TEMP", "4650", 1, -999.0, calcTemperature, true, 0, 0x22},
    {"FUEL L", "583B", 1, -999.0, calcRaw, true, 0, 0x22},
    {"BOOST", "4205", 2, -999.0, calcBoostPressure, true, 0, 0x22}
};

const uint8_t totalParams = sizeof(dbParams) / sizeof(OBDParameter);

// 2. ДИНАМИЧЕСКИЙ КОНФИГУРАТОР СТРАНИЦ
DisplayPage displayPages[] = {
    {"SPEED/RPM", 2, {&dbParams[2], &dbParams[3], nullptr, nullptr}},
    {"ENGINE TEMPS", 2, {&dbParams[0], &dbParams[1], nullptr, nullptr}},
    {"INTAKE AIR", 1, {&dbParams[5], nullptr, nullptr, nullptr}},
    {"TRANS TEMP", 1, {&dbParams[6], nullptr, nullptr, nullptr}},
    {"BOOST PRS", 1, {&dbParams[8], nullptr, nullptr, nullptr}},
    {"FUEL LEVEL", 1, {&dbParams[7], nullptr, nullptr, nullptr}},
    {"BATTERY V", 1, {&dbParams[4], nullptr, nullptr, nullptr}}
  };

const uint8_t totalPages = sizeof(displayPages) / sizeof(DisplayPage);

// Автоматическая сборка динамического запроса (сервис из поля service)
String buildCurrentPageMultiPid()
{
  DisplayPage page = displayPages[currentPage];
  char buf[8];
  snprintf(buf, sizeof(buf), "%02X", page.params[0]->service);
  String req = buf;
  for (uint8_t i = 0; i < page.paramCount; i++)
    req += page.params[i]->pidRequest;
  return req;
}

// УНИВЕРСАЛЬНЫЙ ДИНАМИЧЕСКИЙ МУЛЬТИ-ПАРСЕР С РАЗДЕЛЬНЫМ СГЛАЖИВАНИЕМ
void parseVLinkerResponse(String line)
{
  Serial.printf("\n[RAW CAN ОТВЕТ]: '%s'\n", line.c_str());
  DisplayPage page = displayPages[currentPage];

  // Маркер ответа: service + 0x40 (01→41, 22→62)
  char buf[8];
  snprintf(buf, sizeof(buf), "%02X", page.params[0]->service + 0x40);
  String serviceMarker = buf;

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