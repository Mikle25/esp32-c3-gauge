#include "obd_parameters.h"
#include "b48_pid_data.h"
#include "ble_manager.h"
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
    {"RPM/SPEED", 2, {0x4807, 0x4AB1, 0x0000, 0x0000}},          // Speed & RPM
    {"T COOL/OIL/IAT", 3, {0x4300, 0x4402, 0x580F, 0x0000}}, // Coolant & Oil Temp & Intake air temp,
    {"BOOST ACT/TARG", 2, {0x4205, 0x4AB0, 0x0000, 0x0000}},              // Boost Actual & Boost Target & MAF 0x5818
    {"LAMBDA", 2, {0x5889, 0x5807, 0x0000}},                     // LAMBDA ACT & LAMBDA ADAPT B1 & RAIL ACT FLT
    {"8HP GEAR/TEMP", 2, {0x5881, 0x4650, 0x0000, 0x0000}},      // Transmission
    {"BATTERY STA", 3, {
                           0x5853,
                           0x583C,
                           0x5854,
                       }},                           // Voltage 0x583C
    {"LEVEL FUEL/OIL ", 2, {0x583B, 0x442C, 0x0000}}, // Fuel Level and Oil Level
                                                     // {"TEST MISSFIRE", 1, {0x4B30, 0x0000, 0x0000}}, //1+, 2-, 3+, 4-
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

// ============================================================
//  ГРУППИРОВКА PID: vLinker не обрабатывает запросы с 3-4
//  параметрами, поэтому страница разбивается на группы максимум
//  по 2 PID, которые отправляются последовательно. Парсер response
//  опирается на последнюю отправленную группу (currentGroup*).
// ============================================================
static uint16_t currentGroupPids[2] = {0x0000, 0x0000};
static uint8_t currentGroupCount = 0;

void sendCurrentPageGrouped()
{
  DisplayPage page = displayPages[currentPage];

  // Собираем только реальные (ненулевые) PID страницы
  uint16_t pagePidList[4];
  uint8_t pagePidCount = 0;
  for (uint8_t i = 0; i < page.paramCount && i < 4; i++)
  {
    if (page.paramPids[i] != 0x0000)
      pagePidList[pagePidCount++] = page.paramPids[i];
  }

  // Шлём группами по 2 PID: 3 параметра -> [p1,p2] затем [p3],
  // 4 параметра -> [p1,p2] затем [p3,p4].
  for (uint8_t start = 0; start < pagePidCount; start += 2)
  {
    currentGroupPids[0] = 0x0000;
    currentGroupPids[1] = 0x0000;
    currentGroupCount = 0;

    String req = "22";
    for (uint8_t g = 0; g < 2 && (start + g) < pagePidCount; g++)
    {
      uint16_t pid = pagePidList[start + g];
      currentGroupPids[g] = pid;
      currentGroupCount++;

      char buf[8];
      snprintf(buf, sizeof(buf), "%04X", pid);
      req += buf;
    }

    // ===== DIAG: что именно уходит в шину =====
    Serial.printf("[REQ] page='%s' grp=%d len=%d req='%s'\n",
                  page.label.c_str(), start / 2, req.length(), req.c_str());
    // ==========================================

    sendCommandAndWait(req);
  }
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
  String serviceMarker = "62";

  // ===== DIAG: полный дамп входа парсера =====
  Serial.printf("[PARSE IN] grp=%d len=%d line='%s'\n",
                currentGroupCount, line.length(), line.c_str());
  // ============================================

  int startIdx = line.indexOf(serviceMarker);
  if (startIdx == -1)
  {
    Serial.printf("[PARSE] NO '62' marker in line!\n");
    return;
  }

  int currentPos = startIdx + serviceMarker.length();
  bool updated = false;

  for (uint8_t i = 0; i < currentGroupCount; i++)
  {
    OBDParameter *param = findParamByPid(currentGroupPids[i]);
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