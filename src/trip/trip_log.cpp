#include "hal/log.h"
#include "trip/trip_log.h"
#include <LittleFS.h>
#include <Preferences.h>
#include <stdio.h>
#include <string.h>
#include "app/device_state.h"
#include "config/trip_config.h"
#include "data/profiles.h"
#include "gauge_core/csv_row.h"
#include "gauge_core/trip_stats.h"
#include "health/health_monitor.h"
#include "obd/engine_state.h"
#include "obd/obd_poller.h"
#include "obd/pid_database.h"

static const char *const TRIP_DIR = "/trips";
static constexpr size_t MAX_RECORD_PIDS = gc::MAX_LOG_PIDS;

static bool fsOk = false;
static bool active = false;
static bool endedFull = false; // последняя запись остановилась из-за нехватки места
static uint32_t tripId = 0;
static uint32_t startMs = 0;
static uint32_t lastStatMs = 0, lastSampleMs = 0, lastFlushMs = 0, lastSummaryMs = 0;
static uint32_t offSinceMs = 0, lostSinceMs = 0; // 0 — не отсчитывается
static bool sawRunning = false; // двигатель работал во время записи: на стенде с одним зажиганием не останавливаем
static uint32_t sampleCount = 0;

// Что пишется: копия настроек на момент старта, чтобы запись не менялась на ходу
static uint16_t recPids[MAX_RECORD_PIDS];
static uint8_t recCount = 0;
static uint32_t recIntervalMs = 0;

static gc::TripPidStat pidStats[MAX_RECORD_PIDS];
static char csvBuf[4096]; // вмещает строки между сбросами на флеш
static size_t csvLen = 0;
static char jsonBuf[2048];

bool tripActive() { return active; }
uint32_t tripCurrentId() { return active ? tripId : 0; }
uint32_t tripElapsedS() { return active ? (millis() - startMs) / 1000 : 0; }
bool tripStorageFull() { return endedFull; }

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

static bool storageLow(uint32_t minFree) { return fsFreeBytes() < minFree; }

size_t tripFinishedIds(uint32_t *ids, size_t max)
{
  if (!fsOk)
    return 0;
  static TripFile files[MAX_SCAN_FILES];
  const size_t n = scanTripFiles(files, MAX_SCAN_FILES);
  size_t count = 0;
  char p[32];
  for (size_t i = 0; i < n && count < max; i++)
  {
    tripPath(p, sizeof(p), files[i].id, "csv");
    if (!(active && files[i].id == tripId) && LittleFS.exists(p) && (count == 0 || ids[count - 1] != files[i].id))
      ids[count++] = files[i].id;
  }
  return count;
}

void tripCsvPath(char *buf, size_t size, uint32_t id) { tripPath(buf, size, id, "csv"); }

void tripRemove(uint32_t id) { removeTrip(id); }

// ---------- запись ----------
// false — данные не записались (запись надо остановить)
static bool flushCsv()
{
  if (csvLen == 0)
    return true;
  char p[32];
  tripPath(p, sizeof(p), tripId, "csv");
  File f = LittleFS.open(p, FILE_APPEND);
  const bool ok = f && f.write((const uint8_t *)csvBuf, csvLen) == csvLen;
  f.close();
  if (!ok)
    LOGE("TRIP", "cannot append %u bytes to %s", (unsigned)csvLen, p);
  csvLen = 0;
  return ok;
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

  size_t n = gc::buildTripSummaryJson(jsonBuf, sizeof(jsonBuf), info, pidStats, recCount, alerts, na);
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

// Значение в строку попадает, только если оно свежее: иначе пустая ячейка вместо старого числа
static bool pidFresh(const OBDParameter *p, uint32_t nowMs)
{
  return p && p->hasValue && paramAgeMs(*p, nowMs) <= 2 * recIntervalMs;
}

// nullptr — запись началась, иначе причина для экрана
const char *tripStart(uint32_t nowMs)
{
  if (active)
    return nullptr;
  if (!fsOk)
    return "NO STORAGE";
  if (deviceState != STATE_ACTIVE)
    return "NO LINK";
  if (storageLow(TRIP_MIN_FREE_BYTES + TRIP_START_FREE_BYTES))
    return "STORAGE FULL";

  const gc::LogConfig &log = deviceSettings().log;
  recCount = 0;
  for (uint8_t i = 0; i < log.count && recCount < MAX_RECORD_PIDS; i++)
    if (const OBDParameter *p = findParamByPid(log.pids[i]))
    {
      recPids[recCount] = log.pids[i];
      pidStats[recCount].name = p->label;
      pidStats[recCount].pid = log.pids[i];
      pidStats[recCount].stat.reset();
      recCount++;
    }
  if (recCount == 0)
    return "NO PARAMS";
  recIntervalMs = log.intervalMs;

  Preferences prefs;
  if (!prefs.begin("trip", false))
    return "NVS ERROR"; // без счётчика номер запишется поверх старого файла
  const uint32_t id = prefs.getUInt("next", 1);
  prefs.putUInt("next", id + 1);
  prefs.end();

  tripId = id;
  startMs = lastStatMs = lastSampleMs = lastFlushMs = lastSummaryMs = nowMs;
  offSinceMs = lostSinceMs = 0;
  sawRunning = false;
  sampleCount = 0;
  csvLen = 0;
  healthResetStats();

  char p[32];
  tripPath(p, sizeof(p), tripId, "csv");
  File f = LittleFS.open(p, FILE_WRITE);
  if (!f)
  {
    LOGE("TRIP", "cannot create %s", p);
    return "FILE ERROR";
  }
  f.print("t_ms");
  for (uint8_t i = 0; i < recCount; i++)
  {
    f.print(',');
    f.print(pidStats[i].name);
  }
  f.print('\n');
  f.close();

  active = true;
  endedFull = false;
  pollerSetRecording(recPids, recCount, recIntervalMs);
  LOGI("TRIP", "record %lu started: %u PIDs every %lu ms", (unsigned long)tripId, (unsigned)recCount,
       (unsigned long)recIntervalMs);
  return nullptr;
}

void tripEnd(const char *reason)
{
  if (!active)
    return;
  uint32_t nowMs = millis();
  active = false;
  pollerSetRecording(nullptr, 0, 0);
  flushCsv();
  if (sampleCount == 0)
  {
    removeTrip(tripId);
    LOGI("TRIP", "record %lu empty, removed: %s", (unsigned long)tripId, reason);
    return;
  }
  writeSummary(nowMs, true);
  LOGI("TRIP", "record %lu finished after %lu s (%lu rows): %s", (unsigned long)tripId,
       (unsigned long)((nowMs - startMs) / 1000), (unsigned long)sampleCount, reason);
}

void tripInit()
{
  fsOk = LittleFS.begin(true);
  if (!fsOk)
  {
    LOGE("TRIP", "LittleFS mount failed: record disabled");
    return;
  }
  if (!LittleFS.exists(TRIP_DIR))
    LittleFS.mkdir(TRIP_DIR);
  LOGI("TRIP", "storage: %lu of %lu bytes used", (unsigned long)LittleFS.usedBytes(), (unsigned long)LittleFS.totalBytes());
}

void tripTick(uint32_t nowMs)
{
  if (!fsOk || !active)
    return;

  const bool linkOk = (deviceState == STATE_ACTIVE);
  const EngineState es = engineState(nowMs);

  // конец записи: связи нет или двигатель заглушен дольше TRIP_END_AFTER_MS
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

  if (es == ENGINE_RUNNING)
    sawRunning = true;
  if (linkOk && es == ENGINE_OFF && sawRunning)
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
    for (uint8_t i = 0; i < recCount; i++)
    {
      const OBDParameter *p = findParamByPid(recPids[i]);
      if (pidFresh(p, nowMs))
        pidStats[i].stat.add(paramDisplayValue(*p, false));
    }
  }

  if (nowMs - lastSampleMs >= recIntervalMs)
  {
    lastSampleMs += recIntervalMs; // без накопления ошибки периода
    if (nowMs - lastSampleMs >= recIntervalMs)
      lastSampleMs = nowMs; // сильно опоздали (долгий вызов): не догоняем пачкой строк
    float values[MAX_RECORD_PIDS];
    bool have[MAX_RECORD_PIDS];
    for (uint8_t i = 0; i < recCount; i++)
    {
      const OBDParameter *p = findParamByPid(recPids[i]);
      have[i] = pidFresh(p, nowMs);
      values[i] = have[i] ? paramDisplayValue(*p, false) : 0;
    }
    if (sizeof(csvBuf) - csvLen < TRIP_ROW_MAX && !flushCsv())
    {
      endedFull = true;
      tripEnd("write error");
      return;
    }
    const size_t n = gc::csvRow(csvBuf + csvLen, sizeof(csvBuf) - csvLen, nowMs - startMs, values, have, recCount);
    csvLen += n;
    if (n > 0)
      sampleCount++;
  }

  if (nowMs - lastFlushMs >= TRIP_FLUSH_MS)
  {
    lastFlushMs = nowMs;
    if (!flushCsv() || storageLow(TRIP_MIN_FREE_BYTES)) // неотправленное само не удаляется: запись останавливается
    {
      endedFull = true;
      tripEnd("storage full");
      return;
    }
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
