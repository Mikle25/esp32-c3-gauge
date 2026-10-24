#include "obd_parameters.h"
#include "b48_pid_data.h"
// #include "n55_pid_data.h"

OBDParameter dbParams[B48_PID_DATA_DATA_COUNT];
const uint16_t totalParams = B48_PID_DATA_DATA_COUNT;

const bmw_pid_entry *pid_data = b48_pid_data_data; 

DataType parseDataTypeStr(const char *typeStr)
{
  String s = String(typeStr);
  if (s == "BITFIELD")
    return DT_BITFIELD;
  if (s == "unsigned char")
    return DT_UNSIGNED_CHAR;
  if (s == "signed char")
    return DT_SIGNED_CHAR;
  if (s == "unsigned int")
    return DT_UNSIGNED_INT;
  if (s == "signed int")
    return DT_SIGNED_INT;
  if (s == "unsigned long")
    return DT_UNSIGNED_LONG;
  return DT_SIGNED_LONG;
}

uint8_t getDataLength(DataType dt)
{
  switch (dt)
  {
  case DT_BITFIELD:
  case DT_UNSIGNED_CHAR:
  case DT_SIGNED_CHAR:
    return 1;
  case DT_UNSIGNED_INT:
  case DT_SIGNED_INT:
    return 2;
  case DT_UNSIGNED_LONG:
  case DT_SIGNED_LONG:
    return 4;
  default:
    return 1;
  }
}

// ИСПРАВЛЕНО: Безопасное статическое объявление страниц через числовые PID
DisplayPage displayPages[] = {
    {"DRIVE", 2, {0x4807, 0x4AB1, 0x0000, 0x0000}},      // Speed & RPM 
    {"TEMPS", 2, {0x4300, 0x4402, 0x0000, 0x0000}},      // Coolant & Oil Temp & Intake air temp 0x580F,
    {"BOOST", 2, {0x4205, 0x4AB0, 0x0000, 0x0000}},      // Boost Actual & Boost Target & MAF 0x5818
    {"LAMBDA", 2, {0x5889, 0x5807, 0x0000}},       // LAMBDA ACT & LAMBDA ADAPT B1 & RAIL ACT FLT
    {"AT 8HP", 2, {0x5881, 0x4650, 0x0000, 0x0000}},     // Transmission
    {"BATTERY STA", 2, {0x5853, 0x5852, 0x0000, 0x0000}}, // IBS Voltage & IBS Current
    {"FUEL/OIL LEVEL", 2, {0x583B, 0x442C, 0x0000}}, // Fuel Level and Oil Level
    {"TEST MISSFIRE 1", 1, {0x4B23, 0x0000, 0x0000}},
    {"TEST MISSFIRE 2", 1, {0x4B24, 0x0000, 0x0000}}
};
const uint8_t totalPages = sizeof(displayPages) / sizeof(DisplayPage);

OBDParameter *findParamByPid(uint16_t pid)
{
  for (uint16_t i = 0; i < totalParams; i++)
  {
    if (dbParams[i].pid == pid)
      return &dbParams[i];
  }
  return nullptr;
}

void initObdDatabase()
{
  for (uint16_t i = 0; i < totalParams; i++)
  {
    dbParams[i].pid = pid_data[i].pid;
    dbParams[i].label = pid_data[i].label;
    dbParams[i].units = pid_data[i].units;
    dbParams[i].dataType = parseDataTypeStr(pid_data[i].data_type);
    dbParams[i].multiply = (float)pid_data[i].multiply;
    dbParams[i].divide = (float)pid_data[i].divide;
    dbParams[i].add = (float)pid_data[i].add;

    dbParams[i].value = -999.0f;
    dbParams[i].smoothFilter = true;
    dbParams[i].decimals = pid_data[i].decimals;
    dbParams[i].service = 0x22;
  }
}

String buildCurrentPageMultiPid()
{
  DisplayPage page = displayPages[currentPage];
  String req = "22";

  for (uint8_t i = 0; i < page.paramCount; i++)
  {
    if (page.paramPids[i] != 0x0000)
    {
      char buf[8];
      snprintf(buf, sizeof(buf), "%04X", page.paramPids[i]);
      req += buf;
    }
  }

  // ===== DIAG: что именно уходит в шину =====
  Serial.printf("[REQ] page='%s' len=%d req='%s'\n",
                page.label.c_str(), req.length(), req.c_str());
  // ==========================================
  return req;
}

float executeConversionFormula(int32_t raw, OBDParameter *param)
{
  if (param->dataType == DT_BITFIELD)
    return (float)raw;
  if (param->divide == 0)
    return (float)raw;
  return (((float)raw * param->multiply) / param->divide) + param->add;
}

void parseVLinkerResponse(String line)
{
  DisplayPage page = displayPages[currentPage];
  String serviceMarker = "62";

  // ===== DIAG: полный дамп входа парсера =====
  Serial.printf("[PARSE IN] page='%s' len=%d line='%s'\n",
                page.label.c_str(), line.length(), line.c_str());
  // ============================================

  int startIdx = line.indexOf(serviceMarker);
  if (startIdx == -1)
  {
    Serial.printf("[PARSE] NO '62' marker in line!\n");
    return;
  }

  int currentPos = startIdx + serviceMarker.length();
  bool updated = false;

  for (uint8_t i = 0; i < page.paramCount; i++)
  {
    if (page.paramPids[i] == 0x0000)
      continue;

    OBDParameter *param = findParamByPid(page.paramPids[i]);
    if (param == nullptr)
      continue;

    char pidBuf[8];
    snprintf(pidBuf, sizeof(pidBuf), "%04X", param->pid);
    String pidStr = String(pidBuf);

    // ===== DIAG: состояние курсора перед каждым PID =====
    Serial.printf("[PARSE] i=%d pid=%04X curPos=%d rem='%s'\n",
                  i, param->pid, currentPos,
                  line.substring(currentPos).c_str());
    // ====================================================

    if (line.substring(currentPos).startsWith(pidStr))
    {
      currentPos += pidStr.length();
      uint8_t len = getDataLength(param->dataType);

      Serial.printf("[PARSE] pid=%04X found len=%d rem='%s'\n",
                    param->pid, len, line.substring(currentPos).c_str());

      if (line.length() >= (currentPos + (len * 2)))
      {
        int32_t rawValue = 0;

        if (len == 1)
        {
          int8_t b1 = (int8_t)hexToByte(line[currentPos], line[currentPos + 1]);
          rawValue = (param->dataType == DT_SIGNED_CHAR) ? b1 : (uint8_t)b1;
        }
        else if (len == 2)
        {
          uint8_t b1 = hexToByte(line[currentPos], line[currentPos + 1]);
          uint8_t b2 = hexToByte(line[currentPos + 2], line[currentPos + 3]);
          int16_t combined = ((int16_t)b1 << 8) | b2;
          rawValue = (param->dataType == DT_SIGNED_INT) ? combined : (uint16_t)combined;
        }
        else if (len == 4)
        {
          uint8_t b1 = hexToByte(line[currentPos], line[currentPos + 1]);
          uint8_t b2 = hexToByte(line[currentPos + 2], line[currentPos + 3]);
          uint8_t b3 = hexToByte(line[currentPos + 4], line[currentPos + 5]);
          uint8_t b4 = hexToByte(line[currentPos + 6], line[currentPos + 7]);
          int32_t combined = ((int32_t)b1 << 24) | ((int32_t)b2 << 16) | ((int32_t)b3 << 8) | b4;
          rawValue = (param->dataType == DT_SIGNED_LONG) ? combined : (uint32_t)combined;
        }

        currentPos += (len * 2);
        float newVal = executeConversionFormula(rawValue, param);

        Serial.printf("[PARSE] pid=%04X raw=%ld -> %.2f\n",
                      param->pid, (long)rawValue, newVal);

        if (param->smoothFilter)
        {
          param->value = (param->value < -200.0f) ? newVal : (0.8f * param->value + 0.2f * newVal);
        }
        else
        {
          param->value = newVal;
        }
        updated = true;
      }
      else
      {
        Serial.printf("[PARSE] pid=%04X data truncated (need %d bytes)\n",
                      param->pid, len);
      }
    }
    else
    {
      Serial.printf("[PARSE] pid=%04X NOT FOUND at pos=%d rem='%s'\n",
                    param->pid, currentPos, line.substring(currentPos).c_str());
      // ===== DIAG: resync — есть ли этот PID где-то дальше? =====
      int altIdx = line.indexOf(pidStr, currentPos + 1);
      Serial.printf("[PARSE]   resync: indexOf(pidStr,%d)=%d\n",
                    currentPos + 1, altIdx);
      // ==========================================================
    }
  }
  if (updated)
  {
    updateDisplay();
  }
}
