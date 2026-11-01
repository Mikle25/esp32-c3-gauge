#include "obd_parameters.h"
#include "b48_pid_data.h"
#include "ble_manager.h"
#include "config.h"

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

DisplayPage displayPages[] = {
    {"RPM/SPEED", {0x4807, 0x4AB1, 0x0000, 0x0000}},
    {"TEMPS COOL/OIL/8HP/IAT", {0x4300, 0x5822, 0x4650, 0x580F}},
    {"BOOST:TARG/ACT PEDL", {0x4AB0, 0x4205, 0x480B, 0x0000}},
    {"LAMBDA BEFOR/AFTER", {0x4702, 0x5849, 0x0000, 0x0000}},
    {"CORRECT:ACT/LONG/LTFT", {0x5889, 0x5807, 0x4A9D, 0x0000}},
    {"MAF/MAP/MAF_th", {0x5818, 0x4A2D, 0x4206, 0x0000}},
    {"PRESSURE RAMP/OIL", {0x58EF, 0x586F, 0x0000, 0x0000}},
    {"LEVEL FUEL/OIL ", {0x583B, 0x442C, 0x0000, 0x0000}},
    {"BATTERY STA", {0x5853, 0x583C, 0x5854, 0x586A}},
};
const uint8_t totalPages = sizeof(displayPages) / sizeof(DisplayPage);

OBDParameter *findParamByPid(uint16_t pid)
{
  for (uint16_t i = 0; i < totalParams; i++)
    if (dbParams[i].pid == pid)
      return &dbParams[i];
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
//  НЕБЛОКИРУЮЩИЙ ОПРОС PID
// ============================================================
static uint16_t currentGroupPids[2] = {0x0000, 0x0000};
static uint8_t currentGroupCount = 0;

static uint8_t pendingGroupIndex = 0;
static bool pendingGroupValid = false;

static unsigned long lastPollSentMs = 0;
static bool awaitingResponse = false;

// === ИСПРАВЛЕНО: collectPagePids писал в out[n] вместо out[n++].
// Из-за этого в pagePidList[0] попадал последний PID страницы,
// а pagePidList[1..3] оставались мусором из стека. vLinker получал
// запрос с левыми PID → отвечал ошибкой → данные не парсились → «----». ===
static uint8_t collectPagePids(uint8_t pageIdx, uint16_t *out)
{
  if (pageIdx >= totalPages)
    return 0;
  DisplayPage &page = displayPages[pageIdx];
  uint8_t n = 0;
  for (uint8_t i = 0; i < 4; i++)
  {
    if (page.paramPids[i] != 0x0000)
      out[n++] = page.paramPids[i];
  }
  return n;
}
// ======================================================================

void resetPollQueue()
{
  pendingGroupIndex = 0;
  pendingGroupValid = false;
  awaitingResponse = false;
}

// === ДОБАВЛЕНО: реализация проверки ожидания ===
bool isAwaitingPollResponse()
{
  return awaitingResponse;
}
// ================================================================

bool sendNextPollGroup()
{
  if (!connected)
    return false;

  if (awaitingResponse)
  {
    if (millis() - lastPollSentMs >= PID_RESPONSE_TIMEOUT_MS)
    {
      awaitingResponse = false;
      Serial.println("[POLL] watchdog: response timeout, skip");
    }
    else
    {
      return false;
    }
  }

  uint16_t pagePidList[4];
  uint8_t pagePidCount = collectPagePids(currentPage, pagePidList);
  if (pagePidCount == 0)
    return false;

  uint8_t totalGroups = (pagePidCount + 1) / 2;

  if (pendingGroupIndex >= totalGroups)
  {
    pendingGroupIndex = 0;
    pendingGroupValid = false;
  }

  uint8_t start = pendingGroupIndex * 2;
  uint8_t count = 0;
  uint16_t groupPids[2] = {0x0000, 0x0000};
  for (uint8_t g = 0; g < 2 && (start + g) < pagePidCount; g++)
    groupPids[count++] = pagePidList[start + g];

  currentGroupPids[0] = groupPids[0];
  currentGroupPids[1] = groupPids[1];
  currentGroupCount = count;

  String req = "22";
  for (uint8_t g = 0; g < count; g++)
  {
    char buf[8];
    snprintf(buf, sizeof(buf), "%04X", groupPids[g]);
    req += buf;
  }

  Serial.printf("[REQ] page='%s' grp=%d req='%s'\n",
                displayPages[currentPage].label.c_str(),
                pendingGroupIndex, req.c_str());

  // === ИСПРАВЛЕНО: сбрасываем commandReady перед отправкой.
  // Иначе флаг остаётся true от предыдущего ответа, и sendCommandAndWait
  // (например, для 3E00) может «съесть» PID-ответ. ===
  extern volatile bool commandReady;
  commandReady = false;
  // ====================================================

  String payload = req + "\r";
  pRemoteCharacteristicWrite((uint8_t *)payload.c_str(), payload.length());

  lastPollSentMs = millis();
  awaitingResponse = true;

  pendingGroupIndex++;
  return true;
}

void onPollResponseReceived()
{
  awaitingResponse = false;
}

void clearPageValues(uint8_t pageIdx)
{
  if (pageIdx >= totalPages)
    return;
  DisplayPage &page = displayPages[pageIdx];
  uint8_t n = pageParamCount(page);
  for (uint8_t i = 0; i < n && i < 4; i++)
  {
    OBDParameter *p = findParamByPid(page.paramPids[i]);
    if (p)
      p->value = -999.0f;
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

  int startIdx = line.indexOf(serviceMarker);
  if (startIdx == -1)
    return;

  int currentPos = startIdx + serviceMarker.length();

  for (uint8_t i = 0; i < currentGroupCount; i++)
  {
    OBDParameter *param = findParamByPid(currentGroupPids[i]);
    if (param == nullptr)
      continue;

    char pidBuf[8];
    snprintf(pidBuf, sizeof(pidBuf), "%04X", param->pid);
    String pidStr = String(pidBuf);

    if (line.substring(currentPos).startsWith(pidStr))
    {
      currentPos += pidStr.length();
      uint8_t len = getDataLength(param->dataType);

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

        if (param->smoothFilter)
          param->value = (param->value < -200.0f) ? newVal : (0.8f * param->value + 0.2f * newVal);
        else
          param->value = newVal;
      }
    }
  }
}