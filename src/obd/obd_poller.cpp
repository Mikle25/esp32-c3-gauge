#include "obd/obd_poller.h"
#include "ble/ble_manager.h"
#include "config/obd_config.h"
#include "config/timing_config.h"
#include "data/profiles.h"
#include "obd/dtc.h"
#include "obd/pid_database.h"

// ---- состояние опроса ----
static uint16_t currentGroupPids[MAX_PIDS_PER_REQUEST] = {0x0000, 0x0000};
static uint8_t currentGroupCount = 0;
static uint8_t pendingGroupIndex = 0;
static unsigned long lastPollSentMs = 0;
static bool awaitingResponse = false;
static bool pidPollPaused = false;

// ---- атмосферное давление ----
static bool ambientReceived = false;
static unsigned long lastAmbientPollMs = 0;
static bool ambientPollPending = false;
static unsigned long ambientPollSentMs = 0;

void pausePidPolling() { pidPollPaused = true; }
void resumePidPolling() { pidPollPaused = false; }
bool isAwaitingPollResponse() { return awaitingResponse; }
void onPollResponseReceived() { awaitingResponse = false; }

void sendObdRequest(const String &req)
{
  commandReady = false;
  String payload = req + "\r";
  pRemoteCharacteristicWrite((const uint8_t *)payload.c_str(), payload.length());
  awaitingResponse = true;
  lastPollSentMs = millis();
}

static uint8_t collectPagePids(uint8_t pageIdx, uint16_t *out)
{
  const Profile &pr = profiles[currentProfile];
  if (pageIdx >= pr.pageCount)
    return 0;
  const DisplayPage &page = pr.pages[pageIdx];
  uint8_t n = 0;
  for (uint8_t i = 0; i < MAX_PIDS_PER_PAGE; i++)
    if (page.paramPids[i] != 0x0000)
      out[n++] = page.paramPids[i];
  return n;
}

void resetPollQueue()
{
  pendingGroupIndex = 0;
  awaitingResponse = false;
}

bool sendNextPollGroup()
{
  if (pidPollPaused || !connected)
    return false;

  if (awaitingResponse)
  {
    if (millis() - lastPollSentMs < PID_RESPONSE_TIMEOUT_MS)
      return false;
    awaitingResponse = false;
    Serial.println("[POLL] watchdog: response timeout, skip");
  }

  uint16_t pagePids[MAX_PIDS_PER_PAGE];
  uint8_t pagePidCount = collectPagePids(currentPage, pagePids);
  if (pagePidCount == 0)
    return false;

  uint8_t totalGroups = (pagePidCount + MAX_PIDS_PER_REQUEST - 1) / MAX_PIDS_PER_REQUEST;
  if (pendingGroupIndex >= totalGroups)
    pendingGroupIndex = 0;

  uint8_t start = pendingGroupIndex * MAX_PIDS_PER_REQUEST;
  currentGroupCount = 0;
  currentGroupPids[0] = currentGroupPids[1] = 0x0000;
  for (uint8_t g = 0; g < MAX_PIDS_PER_REQUEST && (start + g) < pagePidCount; g++)
    currentGroupPids[currentGroupCount++] = pagePids[start + g];

  char svc[4];
  snprintf(svc, sizeof(svc), "%02X", UDS_SERVICE_READ);
  String req = svc;
  for (uint8_t g = 0; g < currentGroupCount; g++)
  {
    char buf[8];
    snprintf(buf, sizeof(buf), "%04X", currentGroupPids[g]);
    req += buf;
  }

  Serial.printf("[REQ] profile='%s' page='%s' grp=%d req='%s'\n",
                profiles[currentProfile].name, getCurrentPage().label.c_str(),
                pendingGroupIndex, req.c_str());

  sendObdRequest(req);
  pendingGroupIndex++;
  return true;
}

void pollAmbientIfDue()
{
  if (ambientPollPending)
  {
    if (millis() - ambientPollSentMs > AMBIENT_POLL_TIMEOUT_MS)
    {
      ambientPollPending = false;
      awaitingResponse = false;
      Serial.println("[AMB] watchdog timeout");
    }
    return;
  }

  if (awaitingResponse) // не мешаем основному опросу
    return;

  if (ambientReceived && (millis() - lastAmbientPollMs < AMBIENT_POLL_INTERVAL_MS))
    return;

  Serial.println("[AMB] polling 0x4201");
  currentGroupPids[0] = AMBIENT_PID;
  currentGroupPids[1] = 0x0000;
  currentGroupCount = 1;

  sendObdRequest("224201");
  ambientPollPending = true;
  ambientPollSentMs = millis();
}

void clearPageValues(uint8_t pageIdx)
{
  const Profile &pr = profiles[currentProfile];
  if (pageIdx >= pr.pageCount)
    return;
  const DisplayPage &page = pr.pages[pageIdx];
  for (uint8_t i = 0; i < pageParamCount(page); i++)
    if (OBDParameter *p = findParamByPid(page.paramPids[i]))
      p->value = PARAM_VALUE_UNSET;
}

// ---- разбор ответа ----
static int32_t readRaw(const String &line, int pos, const OBDParameter *param)
{
  uint8_t len = getDataLength(param->dataType);
  uint32_t v = 0;
  for (uint8_t i = 0; i < len; i++)
    v = (v << 8) | hexToByte(line[pos + i * 2], line[pos + i * 2 + 1]);

  switch (param->dataType)
  {
  case DT_SIGNED_CHAR: return (int8_t)v;
  case DT_SIGNED_INT:  return (int16_t)v;
  default:             return (int32_t)v; // беззнаковые и SIGNED_LONG
  }
}

static void applyValue(OBDParameter *param, float newVal)
{
  if (param->smoothFilter && param->value > -200.0f)
    param->value = 0.8f * param->value + 0.2f * newVal;
  else
    param->value = newVal;
}

void parseVLinkerResponse(const String &line)
{
  // Ответ на 0x19 (DTC)
  if (line.startsWith("59"))
  {
    parseDTCResponse(line);
    awaitingResponse = false;
    return;
  }

  int startIdx = line.indexOf("62");
  if (startIdx == -1)
    return;

  int pos = startIdx + 2;

  for (uint8_t i = 0; i < currentGroupCount; i++)
  {
    OBDParameter *param = findParamByPid(currentGroupPids[i]);
    if (!param)
      continue;

    char pidBuf[8];
    snprintf(pidBuf, sizeof(pidBuf), "%04X", param->pid);
    if (!line.substring(pos).startsWith(pidBuf))
      continue;
    pos += 4;

    uint8_t len = getDataLength(param->dataType);
    if (line.length() < (unsigned)(pos + len * 2))
      continue;

    float newVal = executeConversionFormula(readRaw(line, pos, param), param);
    pos += len * 2;
    applyValue(param, newVal);

    if (param->pid == AMBIENT_PID)
    {
      ambientReceived = true;
      lastAmbientPollMs = millis();
      ambientPollPending = false;
      Serial.printf("[AMB] updated: %.3f bar\n", newVal);
    }
  }
}
