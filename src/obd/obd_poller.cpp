#include "hal/log.h"
#include "obd/obd_poller.h"
#include <string.h>
#include "ble/ble_transport.h"
#include "config/obd_config.h"
#include "config/timing_config.h"
#include "data/profiles.h"
#include "gauge_core/poll_scheduler.h"
#include "gauge_core/uds.h"
#include "obd/dtc.h"
#include "obd/pid_database.h"

static_assert(MAX_PIDS_PER_REQUEST == gc::PollRequest::kMaxPids, "MAX_PIDS_PER_REQUEST must match gauge_core PollRequest");

// ---- запрос в полёте ----
struct Outstanding
{
  bool active;
  RequestKind kind;
  uint16_t dids[gc::PollRequest::kMaxPids];
  uint8_t didCount;
  uint32_t sentMs;
  uint32_t timeoutMs;
  char text[24];
};
static Outstanding out = {};

static gc::PollScheduler sched;
static uint32_t lastTickMs = 0;
static uint32_t lastTesterMs = 0;
static bool forcePoll = false;
static bool pidPollPaused = false;
static uint8_t consecutiveTimeouts = 0; // подряд таймаутов ответа
static ObdStats stats;

void pausePidPolling() { pidPollPaused = true; }
void resumePidPolling() { pidPollPaused = false; }
bool isAwaitingPollResponse() { return out.active; }
bool obdLinkLost() { return consecutiveTimeouts >= MAX_LINK_TIMEOUTS; }
void resetLinkMonitor() { consecutiveTimeouts = 0; }
const ObdStats &obdStats() { return stats; }

void pollerSetRecording(const uint16_t *pids, uint8_t n, uint32_t periodMs)
{
  if (!sched.setRecording(pids, n, periodMs))
    LOGE("POLL", "watch list is full, some recorded PIDs will be empty");
}

void pollerInit()
{
  sched.begin(WATCH_EVERY_N);
  out.active = false;
}

bool pollerAddWatch(uint16_t pid, uint32_t periodMs)
{
  if (!trackParam(pid))
  {
    LOGW("POLL", "watch: PID %04X is not in the table", pid);
    return false;
  }
  if (!sched.addWatch(pid, periodMs))
  {
    LOGE("POLL", "watch list is full, PID %04X skipped", pid);
    return false;
  }
  return true;
}

// Атмосферное давление нужно показаниям gauge-PID и обновляется редко — раз в 10 минут
static void registerBuiltinWatch()
{
  pollerAddWatch(AMBIENT_PID, AMBIENT_POLL_INTERVAL_MS);
  pollerAddWatch(SPEED_PID, SPEED_POLL_INTERVAL_MS);
}

void pollerOnConnected(uint32_t nowMs)
{
  registerBuiltinWatch(); // повторная регистрация безопасна (PID уже есть — берётся меньший период)
  sched.resetAll();
  out.active = false;
  consecutiveTimeouts = 0;
  lastTickMs = lastTesterMs = nowMs;
  forcePoll = true;
  pidPollPaused = false;
}

void pollerPageChanged()
{
  sched.resetPage();
  forcePoll = true;
}

bool obdSendRequest(RequestKind kind, const char *req, uint32_t timeoutMs)
{
  if (!connected || out.active)
    return false;
  if (!bleSendLine(req))
    return false;
  out.active = true;
  out.kind = kind;
  out.didCount = 0;
  out.sentMs = millis();
  out.timeoutMs = timeoutMs;
  strncpy(out.text, req, sizeof(out.text) - 1);
  out.text[sizeof(out.text) - 1] = '\0';
  stats.requests++;
  return true;
}

static uint8_t collectPagePids(uint8_t pageIdx, uint16_t *outPids)
{
  const Profile &pr = profiles[currentProfile];
  if (pageIdx >= pr.pageCount)
    return 0;
  const DisplayPage &page = pr.pages[pageIdx];
  uint8_t n = 0;
  for (uint8_t i = 0; i < MAX_PIDS_PER_PAGE; i++)
    if (page.paramPids[i] != 0x0000)
      outPids[n++] = page.paramPids[i];
  return n;
}

static void completeOutstanding(uint32_t nowMs)
{
  uint32_t latency = nowMs - out.sentMs;
  stats.responses++;
  stats.latencySumMs += latency;
  if (latency > stats.latencyMaxMs)
    stats.latencyMaxMs = latency;
  out.active = false;
  consecutiveTimeouts = 0;
}

static void sendPollRequest(const gc::PollRequest &req, uint32_t nowMs)
{
  char text[24];
  int n = snprintf(text, sizeof(text), "%02X", UDS_SERVICE_READ);
  for (uint8_t i = 0; i < req.count && n > 0 && (size_t)n < sizeof(text) - 5; i++)
    n += snprintf(text + n, sizeof(text) - n, "%04X", req.pids[i]);

  LOGD("REQ", "%s profile='%s' page='%s' req='%s'", req.watch ? "watch" : "page", profiles[currentProfile].name,
       getCurrentPage().label, text);

  if (!obdSendRequest(req.watch ? REQ_WATCH : REQ_POLL, text, PID_RESPONSE_TIMEOUT_MS))
    return;
  out.didCount = req.count;
  for (uint8_t i = 0; i < req.count; i++)
  {
    out.dids[i] = req.pids[i];
    if (OBDParameter *p = findParamByPid(req.pids[i]))
      p->lastReqMs = nowMs;
  }
}

void pollerTick(uint32_t nowMs)
{
  if (out.active && (uint32_t)(nowMs - out.sentMs) >= out.timeoutMs)
  {
    out.active = false;
    consecutiveTimeouts++;
    stats.timeouts++;
    LOGW("POLL", "timeout for '%s' (%u in a row)", out.text, consecutiveTimeouts);
  }
  if (out.active)
    return;

  if (nowMs - lastTesterMs >= TESTER_PRESENT_INTERVAL)
  {
    lastTesterMs = nowMs;
    obdSendRequest(REQ_TESTER, "3E00", PID_RESPONSE_TIMEOUT_MS); // TesterPresent
    return;
  }

  if (pidPollPaused)
    return;
  if (!forcePoll && nowMs - lastTickMs < PID_POLL_INTERVAL)
    return;
  forcePoll = false;
  lastTickMs = nowMs;

  uint16_t pagePids[MAX_PIDS_PER_PAGE];
  uint8_t pageCount = collectPagePids(currentPage, pagePids);
  gc::PollRequest req;
  if (sched.next(nowMs, pagePids, pageCount, &req))
    sendPollRequest(req, nowMs);
}

void clearPageValues(uint8_t pageIdx)
{
  const Profile &pr = profiles[currentProfile];
  if (pageIdx >= pr.pageCount)
    return;
  const DisplayPage &page = pr.pages[pageIdx];
  for (uint8_t i = 0; i < pageParamCount(page); i++)
    if (OBDParameter *p = findParamByPid(page.paramPids[i]))
      paramClear(*p);
}

// ---- разбор ответа ----
static bool requested(uint16_t did)
{
  for (uint8_t i = 0; i < out.didCount; i++)
    if (out.dids[i] == did)
      return true;
  return false;
}

static void handleReadResponse(const char *line, uint32_t nowMs)
{
  gc::DidValue vals[MAX_PIDS_PER_PAGE > 8 ? MAX_PIDS_PER_PAGE : 8];
  gc::ReadResult rr = gc::parseReadByDid(line, pidDidLookup, nullptr, vals, sizeof(vals) / sizeof(vals[0]));

  bool matched = false;
  for (size_t i = 0; i < rr.count; i++)
  {
    OBDParameter *p = findParamByPid(vals[i].did);
    if (!p)
      continue; // lookup уже отсёк бы неизвестные, сюда не попадаем
    float v = gc::applyFormula(vals[i].raw, p->dataType == gc::DT_BITFIELD, p->multiply, p->divide, p->add);
    paramApplyValue(*p, v, nowMs);
    p->okCount++;
    sched.noteOk(p->pid, nowMs);
    if (out.active && requested(p->pid))
      matched = true;

    LOGD("PID", "%04X %-5s raw=%ld val=%.*f %s (filtered=%.*f%s)", p->pid, p->label, (long)vals[i].raw, p->decimals, v,
         p->units, p->decimals, p->value, p->gauge ? ", gauge" : "");
    if (p->pid == AMBIENT_PID)
      LOGI("AMB", "updated: %.3f bar", v);
  }

  if (rr.status != gc::RS_OK)
    LOGW("OBD", "read response status=%d count=%u consumed=%u: '%s' for req '%s'", (int)rr.status, (unsigned)rr.count,
         (unsigned)rr.consumed, line, out.text);

  if (!out.active)
  {
    if (rr.count > 0)
      stats.late++; // данные корректны и приняты, но запрос уже снят по таймауту
    return;
  }

  if (matched)
  {
    for (uint8_t i = 0; i < out.didCount; i++) // запрошенные PID, которых нет в ответе
    {
      bool found = false;
      for (size_t k = 0; k < rr.count; k++)
        if (vals[k].did == out.dids[i])
          found = true;
      if (!found)
        if (OBDParameter *p = findParamByPid(out.dids[i]))
        {
          p->missCount++;
          LOGW("PID", "%04X (%s) missing in response '%s'", p->pid, p->label, line);
        }
    }
    completeOutstanding(nowMs);
  }
  else if (rr.count == 0)
  {
    stats.unparsed++; // ответ есть, но разобрать нечего: двигаемся дальше, не ждём таймаут
    completeOutstanding(nowMs);
  }
  else
  {
    stats.late++; // чужие DID (ответ на предыдущий запрос, пришедший после таймаута): ждём свой
  }
}

void onAdapterLine(const char *line)
{
  uint32_t now = millis();
  switch (gc::classifyResponse(line))
  {
  case gc::RK_READ_DID:
    handleReadResponse(line, now);
    break;

  case gc::RK_DTC:
    parseDTCResponse(line);
    if (out.active && out.kind == REQ_DTC)
      completeOutstanding(now);
    break;

  case gc::RK_NEGATIVE:
  {
    uint8_t svc = 0, nrc = 0;
    gc::parseNegative(line, &svc, &nrc);
    if (nrc == 0x78) // responsePending: ЭБУ ещё думает, продолжаем ждать (таймаут по-прежнему действует)
    {
      LOGD("OBD", "response pending for '%s'", out.text);
      break;
    }
    stats.negative++;
    LOGW("OBD", "negative response: service=%02X NRC=%02X (%s) for req '%s'", svc, nrc, gc::nrcName(nrc), out.text);
    if (out.active)
      completeOutstanding(now);
    break;
  }

  case gc::RK_TESTER_PRESENT:
    LOGD("OBD", "TesterPresent ack");
    if (out.active && out.kind == REQ_TESTER)
      completeOutstanding(now);
    break;

  case gc::RK_SESSION:
  case gc::RK_NONE:
    break; // ответы инициализации адаптера разбирает vlinker_adapter

  case gc::RK_ADAPTER_ERROR:
  case gc::RK_UNKNOWN:
    if (out.active)
    {
      stats.unparsed++;
      LOGW("OBD", "%s '%s' for req '%s'", gc::isAdapterErrorText(line) ? "adapter error" : "unrecognized response", line,
           out.text);
      completeOutstanding(now);
    }
    else
      LOGD("OBD", "line outside of a request: '%s'", line);
    break;
  }
}

// ---- статистика ----
void logPollStats()
{
  unsigned long now = millis();
  float avgLat = stats.responses ? (float)stats.latencySumMs / stats.responses : 0;
  LOGI("STAT", "req=%lu resp=%lu timeouts=%lu nrc=%lu unparsed=%lu late=%lu | latency avg=%.0f max=%lu ms | heap=%u min=%u",
       (unsigned long)stats.requests, (unsigned long)stats.responses, (unsigned long)stats.timeouts,
       (unsigned long)stats.negative, (unsigned long)stats.unparsed, (unsigned long)stats.late, avgLat,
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

void obdPrintStats(Print &out)
{
  float avgLat = stats.responses ? (float)stats.latencySumMs / stats.responses : 0;
  out.printf("req=%lu resp=%lu timeouts=%lu nrc=%lu unparsed=%lu late=%lu latency avg=%.0f max=%lu ms heap=%u min=%u\n",
             (unsigned long)stats.requests, (unsigned long)stats.responses, (unsigned long)stats.timeouts,
             (unsigned long)stats.negative, (unsigned long)stats.unparsed, (unsigned long)stats.late, avgLat,
             (unsigned long)stats.latencyMaxMs, (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap());
  out.printf("tracked PIDs=%u, watch PIDs=%u\n", (unsigned)trackedParamCount(), (unsigned)sched.watchCount());
  for (size_t i = 0; i < sched.watchCount(); i++)
  {
    const OBDParameter *p = findParamByPid(sched.watchPid(i));
    if (!p)
      continue;
    if (p->hasValue)
      out.printf("  %04X %-5s %.*f %s age=%lu ms ok=%lu miss=%lu (every %lu ms)\n", p->pid, p->label, p->decimals,
                 paramDisplayValue(*p), p->units, (unsigned long)paramAgeMs(*p, millis()), (unsigned long)p->okCount,
                 (unsigned long)p->missCount, (unsigned long)sched.watchPeriod(i));
    else
      out.printf("  %04X %-5s no data ok=%lu miss=%lu (every %lu ms)\n", p->pid, p->label, (unsigned long)p->okCount,
                 (unsigned long)p->missCount, (unsigned long)sched.watchPeriod(i));
  }
}
