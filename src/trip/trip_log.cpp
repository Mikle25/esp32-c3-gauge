#include "hal/log.h"
#include "trip/trip_log.h"
#include <LittleFS.h>
#include <Preferences.h>
#include <stdio.h>
#include <string.h>
#include "app/device_state.h"
#include "config/obd_config.h"
#include "config/trip_config.h"
#include "gauge_core/trip_stats.h"
#include "health/health_monitor.h"
#include "obd/engine_state.h"
#include "obd/obd_poller.h"
#include "obd/pid_database.h"

static const char *const TRIP_DIR = "/trips";

static bool fsOk = false;
static bool active = false;
static uint32_t tripId = 0;
static uint32_t startMs = 0;
static uint32_t lastStatMs = 0, lastSampleMs = 0, lastFlushMs = 0, lastSummaryMs = 0;
static uint32_t offSinceMs = 0, lostSinceMs = 0; // 0 — не отсчитывается
static uint32_t sampleCount = 0;

static gc::TripPidStat pidStats[TRIP_PID_COUNT];
static char csvBuf[4096]; // вмещает все строки за TRIP_FLUSH_MS
static size_t csvLen = 0;
static char jsonBuf[2048];

bool tripActive() { return active; }
uint32_t tripCurrentId() { return active ? tripId : 0; }

// ---------- пути и файлы ----------
static void tripPath(char *buf, size_t sz, uint32_t id, const char *ext)
{
  snprintf(buf, sz, "%s/t%04lu.%s", TRIP_DIR, (unsigned long)id, ext);
}

// "t0007.csv" (или полный путь) -> id; false, если имя не наше
static bool parseTripName(const char *path, uint32_t *id)
{
  const char *base = strrchr(path, '/');
  base = base ? base + 1 : path;
  unsigned long v = 0;
  char ext[8] = "";
  if (sscanf(base, "t%lu.%7s", &v, ext) != 2)
    return false;
  if (strcmp(ext, "csv") != 0 && strcmp(ext, "json") != 0)
    return false;
  *id = (uint32_t)v;
  return true;
}

struct TripFile
{
  uint32_t id;
  uint32_t size;
};
static constexpr size_t MAX_SCAN_FILES = 96;

// Все файлы журнала. Возвращает количество (не больше max).
static size_t scanTripFiles(TripFile *list, size_t max)
{
  size_t n = 0;
  File dir = LittleFS.open(TRIP_DIR);
  if (!dir || !dir.isDirectory())
    return 0;
  File f = dir.openNextFile();
  while (f && n < max)
  {
    uint32_t id;
    if (!f.isDirectory() && parseTripName(f.path(), &id))
    {
      list[n].id = id;
      list[n].size = (uint32_t)f.size();
      n++;
    }
    f = dir.openNextFile();
  }
  return n;
}

static void removeTrip(uint32_t id)
{
  char p[32];
  tripPath(p, sizeof(p), id, "csv");
  LittleFS.remove(p);
  tripPath(p, sizeof(p), id, "json");
  LittleFS.remove(p);
}

static uint32_t fsFreeBytes() { return (uint32_t)(LittleFS.totalBytes() - LittleFS.usedBytes()); }

// Удаляет самые старые поездки, пока журнал больше лимита или на разделе мало места
static void pruneTrips(uint32_t keepId)
{
  static TripFile files[MAX_SCAN_FILES];
  for (int guard = 0; guard < 64; guard++)
  {
    size_t n = scanTripFiles(files, MAX_SCAN_FILES);
    uint32_t total = 0;
    bool haveOld = false;
    uint32_t oldest = 0;
    for (size_t i = 0; i < n; i++)
    {
      total += files[i].size;
      if (files[i].id == keepId)
        continue;
      if (!haveOld || files[i].id < oldest)
      {
        oldest = files[i].id;
        haveOld = true;
      }
    }
    if ((total <= TRIP_MAX_BYTES && fsFreeBytes() >= TRIP_MIN_FREE_BYTES) || !haveOld)
      return;
    LOGI("TRIP", "pruning trip %lu (log %lu B, free %lu B)", (unsigned long)oldest, (unsigned long)total,
         (unsigned long)fsFreeBytes());
    removeTrip(oldest);
  }
}

// ---------- запись ----------
static void flushCsv()
{
  if (csvLen == 0)
    return;
  char p[32];
  tripPath(p, sizeof(p), tripId, "csv");
  File f = LittleFS.open(p, FILE_APPEND);
  if (!f)
  {
    LOGE("TRIP", "cannot append to %s", p);
    csvLen = 0;
    return;
  }
  f.write((const uint8_t *)csvBuf, csvLen);
  f.close();
  csvLen = 0;
}

static void writeSummary(uint32_t nowMs, bool finished)
{
  gc::TripAlertStat alerts[gc::HealthEngine::kMaxRules];
  const gc::HealthEngine &he = healthEngine();
  size_t na = he.ruleCount();
  for (size_t i = 0; i < na; i++)
  {
    alerts[i].id = he.rule(i).id;
    alerts[i].peak = he.peak(i);
    alerts[i].raised = he.raisedCount(i);
    alerts[i].peakMetric = he.peakMetric(i);
  }

  gc::TripInfo info;
  info.id = tripId;
  info.durationS = (nowMs - startMs) / 1000;
  info.sampleCount = sampleCount;
  info.finished = finished;

  size_t n = gc::buildTripSummaryJson(jsonBuf, sizeof(jsonBuf), info, pidStats, TRIP_PID_COUNT, alerts, na);
  if (n == 0)
  {
    LOGE("TRIP", "summary does not fit in %u bytes", (unsigned)sizeof(jsonBuf));
    return;
  }
  char p[32];
  tripPath(p, sizeof(p), tripId, "json");
  File f = LittleFS.open(p, FILE_WRITE);
  if (!f)
  {
    LOGE("TRIP", "cannot write %s", p);
    return;
  }
  f.write((const uint8_t *)jsonBuf, n);
  f.close();
}

static bool pidFresh(const OBDParameter *p, uint32_t pollMs, uint32_t nowMs)
{
  if (!p || !p->hasValue)
    return false;
  uint32_t maxAge = 3 * pollMs;
  if (maxAge < 10000)
    maxAge = 10000;
  return paramAgeMs(*p, nowMs) <= maxAge;
}

static uint32_t retryStartAtMs = 0; // после неудачного старта (ФС) не пытаемся чаще раза в 30 с

static void startTrip(uint32_t nowMs)
{
  if (retryStartAtMs != 0 && (int32_t)(nowMs - retryStartAtMs) < 0)
    return;
  retryStartAtMs = 0;

  Preferences prefs;
  uint32_t id = 1;
  if (prefs.begin("trip", false))
  {
    id = prefs.getUInt("next", 1);
    prefs.putUInt("next", id + 1);
    prefs.end();
  }
  pruneTrips(0);

  tripId = id;
  startMs = lastStatMs = lastSampleMs = lastFlushMs = lastSummaryMs = nowMs;
  offSinceMs = lostSinceMs = 0;
  sampleCount = 0;
  csvLen = 0;
  for (size_t i = 0; i < TRIP_PID_COUNT; i++)
    pidStats[i].stat.reset();
  healthResetStats();

  char p[32];
  tripPath(p, sizeof(p), tripId, "csv");
  File f = LittleFS.open(p, FILE_WRITE);
  if (!f)
  {
    LOGE("TRIP", "cannot create %s", p);
    retryStartAtMs = nowMs + 30000;
    return;
  }
  f.print("t_s");
  for (size_t i = 0; i < TRIP_PID_COUNT; i++)
  {
    f.print(',');
    f.print(TRIP_PIDS[i].name);
  }
  f.print('\n');
  f.close();

  active = true;
  LOGI("TRIP", "trip %lu started", (unsigned long)tripId);
}

void tripEnd(const char *reason)
{
  if (!active)
    return;
  uint32_t nowMs = millis();
  active = false;
  flushCsv();
  uint32_t durationS = (nowMs - startMs) / 1000;
  if (durationS < TRIP_MIN_KEEP_S)
  {
    removeTrip(tripId);
    LOGI("TRIP", "trip %lu discarded (%lu s < %lu s): %s", (unsigned long)tripId, (unsigned long)durationS,
         (unsigned long)TRIP_MIN_KEEP_S, reason);
    return;
  }
  writeSummary(nowMs, true);
  LOGI("TRIP", "trip %lu finished after %lu s (%lu samples): %s", (unsigned long)tripId, (unsigned long)durationS,
       (unsigned long)sampleCount, reason);
}

void tripInit()
{
  for (size_t i = 0; i < TRIP_PID_COUNT; i++)
  {
    pidStats[i].name = TRIP_PIDS[i].name;
    pidStats[i].pid = TRIP_PIDS[i].pid;
  }

  fsOk = LittleFS.begin(true);
  if (!fsOk)
  {
    LOGE("TRIP", "LittleFS mount failed: trip log disabled");
    return;
  }
  if (!LittleFS.exists(TRIP_DIR))
    LittleFS.mkdir(TRIP_DIR);

  for (size_t i = 0; i < TRIP_PID_COUNT; i++)
    pollerAddWatch(TRIP_PIDS[i].pid, TRIP_PIDS[i].pollMs);

  pruneTrips(0);
  LOGI("TRIP", "log ready: %lu of %lu bytes used", (unsigned long)LittleFS.usedBytes(), (unsigned long)LittleFS.totalBytes());
}

void tripTick(uint32_t nowMs)
{
  if (!fsOk)
    return;

  const bool linkOk = (deviceState == STATE_ACTIVE);
  const EngineState es = engineState(nowMs);

  if (!active)
  {
    if (linkOk && es == ENGINE_RUNNING)
      startTrip(nowMs);
    return;
  }

  // конец поездки: связи нет или двигатель заглушен дольше TRIP_END_AFTER_MS
  if (linkOk)
    lostSinceMs = 0;
  else if (lostSinceMs == 0)
  {
    lostSinceMs = nowMs;
    flushCsv(); // ЭБУ замолчал — возможно, выключили зажигание
  }
  else if (nowMs - lostSinceMs >= TRIP_END_AFTER_MS)
  {
    tripEnd("link lost");
    return;
  }

  if (linkOk && es == ENGINE_OFF)
  {
    if (offSinceMs == 0)
    {
      offSinceMs = nowMs;
      flushCsv(); // заглушили двигатель — питание могут снять в любой момент
    }
    else if (nowMs - offSinceMs >= TRIP_END_AFTER_MS)
    {
      tripEnd("engine off");
      return;
    }
  }
  else if (es == ENGINE_RUNNING)
    offSinceMs = 0;

  if (nowMs - lastStatMs >= TRIP_STAT_MS)
  {
    lastStatMs = nowMs;
    for (size_t i = 0; i < TRIP_PID_COUNT; i++)
    {
      const OBDParameter *p = findParamByPid(TRIP_PIDS[i].pid);
      if (pidFresh(p, TRIP_PIDS[i].pollMs, nowMs))
        pidStats[i].stat.add(paramDisplayValue(*p));
    }
  }

  if (nowMs - lastSampleMs >= TRIP_SAMPLE_MS)
  {
    lastSampleMs = nowMs;
    if (sizeof(csvBuf) - csvLen < 160)
      flushCsv();
    int n = snprintf(csvBuf + csvLen, sizeof(csvBuf) - csvLen, "%lu", (unsigned long)((nowMs - startMs) / 1000));
    if (n > 0)
      csvLen += (size_t)n;
    for (size_t i = 0; i < TRIP_PID_COUNT; i++)
    {
      const OBDParameter *p = findParamByPid(TRIP_PIDS[i].pid);
      if (pidFresh(p, TRIP_PIDS[i].pollMs, nowMs))
        n = snprintf(csvBuf + csvLen, sizeof(csvBuf) - csvLen, ",%.2f", (double)paramDisplayValue(*p));
      else
        n = snprintf(csvBuf + csvLen, sizeof(csvBuf) - csvLen, ",");
      if (n > 0)
        csvLen += (size_t)n;
    }
    if (csvLen < sizeof(csvBuf) - 1)
      csvBuf[csvLen++] = '\n';
    sampleCount++;
  }

  if (nowMs - lastFlushMs >= TRIP_FLUSH_MS)
  {
    lastFlushMs = nowMs;
    flushCsv();
  }
  if (nowMs - lastSummaryMs >= TRIP_SUMMARY_MS)
  {
    lastSummaryMs = nowMs;
    writeSummary(nowMs, false);
  }
}

// ---------- Serial-команды ----------
void tripPrintList(Print &out)
{
  if (!fsOk)
  {
    out.println("trip log: filesystem not mounted");
    return;
  }
  File dir = LittleFS.open(TRIP_DIR);
  out.printf("trip log: %lu of %lu bytes used, current trip: %lu\n", (unsigned long)LittleFS.usedBytes(),
             (unsigned long)LittleFS.totalBytes(), (unsigned long)tripCurrentId());
  if (!dir || !dir.isDirectory())
    return;
  File f = dir.openNextFile();
  while (f)
  {
    if (!f.isDirectory())
      out.printf("  %-14s %lu B\n", f.name(), (unsigned long)f.size());
    f = dir.openNextFile();
  }
}

bool tripPrintFile(Print &out, uint32_t id, bool summary)
{
  if (!fsOk)
    return false;
  if (active && id == tripId)
    flushCsv(); // чтобы в выводе были последние строки
  char p[32];
  tripPath(p, sizeof(p), id, summary ? "json" : "csv");
  File f = LittleFS.open(p, FILE_READ);
  if (!f)
    return false;
  uint8_t buf[128];
  while (f.available())
  {
    size_t n = f.read(buf, sizeof(buf));
    if (n == 0)
      break;
    out.write(buf, n);
  }
  f.close();
  out.println();
  return true;
}

void tripEraseAll(Print &out)
{
  if (!fsOk)
    return;
  static TripFile files[MAX_SCAN_FILES];
  size_t n = scanTripFiles(files, MAX_SCAN_FILES);
  unsigned removed = 0;
  for (size_t i = 0; i < n; i++)
  {
    if (active && files[i].id == tripId)
      continue;
    removeTrip(files[i].id);
    removed++;
  }
  out.printf("removed %u files\n", removed);
}
