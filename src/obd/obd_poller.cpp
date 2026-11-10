#include "hal/log.h"
#include "obd/obd_poller.h"
#include "ble/ble_transport.h"
#include "config/obd_config.h"
#include "config/timing_config.h"
#include "data/profiles.h"
#include "obd/dtc.h"
#include "obd/pid_database.h"
#include <string.h>

// ---- состояние опроса ----
static uint16_t currentGroupPids[MAX_PIDS_PER_REQUEST] = {0x0000, 0x0000};
static uint8_t currentGroupCount = 0;
static uint8_t pendingGroupIndex = 0;
static unsigned long lastPollSentMs = 0;
static bool awaitingResponse = false;
static bool pidPollPaused = false;
static uint8_t consecutiveTimeouts = 0; // подряд таймаутов ответа
static ObdStats stats;
static char lastRequest[24] = "";

// ---- атмосферное давление ----
static bool ambientReceived = false;
static unsigned long lastAmbientPollMs = 0;
static bool ambientPollPending = false;
static unsigned long ambientPollSentMs = 0;

void pausePidPolling() { pidPollPaused = true; }
void resumePidPolling() { pidPollPaused = false; }
bool isAwaitingPollResponse() { return awaitingResponse; }
bool obdLinkLost() { return consecutiveTimeouts >= MAX_LINK_TIMEOUTS; }
void resetLinkMonitor() { consecutiveTimeouts = 0; }

// Обработчик строк от адаптера (вызывается из blePoll в потоке loop)
void onAdapterLine(const String &line)
{
  unsigned long latency = millis() - lastPollSentMs;
  stats.responses++;
  stats.latencySumMs += latency;
  if (latency > stats.latencyMaxMs)
    stats.latencyMaxMs = latency;
  parseVLinkerResponse(line);
  awaitingResponse = false;
  consecutiveTimeouts = 0;
}

void sendObdRequest(const String &req)
{
  strncpy(lastRequest, req.c_str(), sizeof(lastRequest) - 1);
  lastRequest[sizeof(lastRequest) - 1] = '\0';
  stats.requests++;
  bleSendLine(req);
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
    consecutiveTimeouts++;
    stats.timeouts++;
    LOGW("POLL", "watchdog: response timeout, skip (%u)", consecutiveTimeouts);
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

  LOGD("REQ", "profile='%s' page='%s' grp=%d req='%s'",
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
      consecutiveTimeouts++;
      stats.timeouts++;
      LOGW("AMB", "watchdog timeout");
    }
    return;
  }

  if (awaitingResponse) // не мешаем основному опросу
    return;

  if (ambientReceived && (millis() - lastAmbientPollMs < AMBIENT_POLL_INTERVAL_MS))
    return;

  LOGD("AMB", "polling 0x4201");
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

static const char *nrcName(uint8_t nrc)
{
  switch (nrc)
  {
  case 0x10: return "generalReject";
  case 0x11: return "serviceNotSupported";
  case 0x12: return "subFunctionNotSupported";
  case 0x13: return "incorrectMessageLength";
  case 0x14: return "responseTooLong";
  case 0x21: return "busyRepeatRequest";
  case 0x22: return "conditionsNotCorrect";
  case 0x24: return "requestSequenceError";
  case 0x31: return "requestOutOfRange (PID не поддерживается)";
  case 0x33: return "securityAccessDenied";
  case 0x78: return "responsePending";
  case 0x7F: return "serviceNotSupportedInActiveSession";
  default:   return "?";
  }
}

// Ошибки самого адаптера (ELM-совместимые), приходят текстом
static bool isAdapterError(const String &line)
{
  static const char *const ERRORS[] = {"NODATA", "?", "CANERROR", "BUSBUSY", "BUSERROR", "BUFFERFULL",
                                       "UNABLETOCONNECT", "STOPPED", "ERROR", "FBERROR", "DATAERROR"};
  for (const char *e : ERRORS)
    if (line.indexOf(e) != -1)
      return true;
  return false;
}

void parseVLinkerResponse(const String &line)
{
  // Ответ на 0x19 (DTC)
  if (line.startsWith("59"))
  {
    parseDTCResponse(line);
    return;
  }

  // Отрицательный ответ: 7F <service> <NRC>
  if (line.startsWith("7F") && line.length() >= 6)
  {
    uint8_t nrc = hexToByte(line[4], line[5]);
    stats.negative++;
    LOGW("OBD", "negative response: service=%.2s NRC=%02X (%s) for req '%s'",
         line.c_str() + 2, nrc, nrcName(nrc), lastRequest);
    return;
  }

  if (line.startsWith("7E"))
  {
    LOGD("OBD", "TesterPresent ack");
    return;
  }

  int startIdx = line.indexOf("62");
  if (startIdx == -1)
  {
    stats.unparsed++;
    if (isAdapterError(line))
      LOGW("OBD", "adapter error '%s' for req '%s'", line.c_str(), lastRequest);
    else
      LOGW("OBD", "unrecognized response '%s' for req '%s'", line.c_str(), lastRequest);
    return;
  }

  int pos = startIdx + 2;

  for (uint8_t i = 0; i < currentGroupCount; i++)
  {
    OBDParameter *param = findParamByPid(currentGroupPids[i]);
    if (!param)
    {
      LOGW("PID", "%04X not in database", currentGroupPids[i]);
      continue;
    }

    char pidBuf[8];
    snprintf(pidBuf, sizeof(pidBuf), "%04X", param->pid);
    if (!line.substring(pos).startsWith(pidBuf))
    {
      param->missCount++;
      LOGW("PID", "%s (%s) missing in response '%s'", pidBuf, param->label, line.c_str());
      continue;
    }
    pos += 4;

    uint8_t len = getDataLength(param->dataType);
    if (line.length() < (unsigned)(pos + len * 2))
    {
      param->missCount++;
      LOGW("PID", "%s (%s) truncated: need %u data bytes, line='%s'", pidBuf, param->label, len, line.c_str());
      continue;
    }

    int32_t raw = readRaw(line, pos, param);
    float newVal = executeConversionFormula(raw, param);
    pos += len * 2;
    applyValue(param, newVal);
    param->okCount++;
    param->lastUpdateMs = millis();

    LOGD("PID", "%s %-5s raw=%ld val=%.*f %s (filtered=%.*f%s)", pidBuf, param->label, (long)raw,
         param->decimals, newVal, param->units, param->decimals, param->value,
         param->gauge ? ", gauge" : "");

    if (param->pid == AMBIENT_PID)
    {
      ambientReceived = true;
      lastAmbientPollMs = millis();
      ambientPollPending = false;
      LOGI("AMB", "updated: %.3f bar", newVal);
    }
  }

  if (pos < (int)line.length())
    LOGD("OBD", "unused tail in response: '%s'", line.c_str() + pos);
}

// ---- статистика ----
void logPollStats()
{
  unsigned long now = millis();
  float avgLat = stats.responses ? (float)stats.latencySumMs / stats.responses : 0;
  LOGI("STAT", "req=%lu resp=%lu timeouts=%lu nrc=%lu unparsed=%lu | latency avg=%.0f max=%lu ms | heap=%u min=%u",
       (unsigned long)stats.requests, (unsigned long)stats.responses, (unsigned long)stats.timeouts,
       (unsigned long)stats.negative, (unsigned long)stats.unparsed, avgLat,
       (unsigned long)stats.latencyMaxMs, (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap());

  // PID текущей страницы
  const DisplayPage &page = getCurrentPage();
  for (uint8_t i = 0; i < pageParamCount(page); i++)
  {
    const OBDParameter *p = findParamByPid(page.paramPids[i]);
    if (!p)
      continue;
    if (paramHasValue(*p))
      LOGI("STAT", "  %04X %-5s ok=%lu miss=%lu value=%.*f %s age=%lu ms", p->pid, p->label,
           (unsigned long)p->okCount, (unsigned long)p->missCount, p->decimals, paramDisplayValue(*p),
           p->units, now - p->lastUpdateMs);
    else
      LOGW("STAT", "  %04X %-5s NO DATA ok=%lu miss=%lu", p->pid, p->label,
           (unsigned long)p->okCount, (unsigned long)p->missCount);
  }
}
