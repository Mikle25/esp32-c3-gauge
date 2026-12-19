#include "hal/log.h"
#include "obd/pid_database.h"
#include <string.h>
#include "config/obd_config.h"
#include "data/b48_pid_data.h"
#include "data/gauge_pids.h"
#include "data/profiles.h"
#include "gauge_core/smoothing.h"

static OBDParameter params[MAX_TRACKED_PARAMS];
static uint8_t trackedCount = 0;
// Индекс PID: строка таблицы, а дальше — правки из настроек (замены и новые PID)
static uint8_t slotOf[B48_PID_DATA_DATA_COUNT + gc::MAX_PID_OVERRIDES]; // индекс -> слот в params, 0xFF — нет
static bool tableSorted = true;
static OBDParameter *ambientParam = nullptr;

static gc::DataType parseDataTypeStr(const char *s)
{
  if (!strcmp(s, "BITFIELD"))      return gc::DT_BITFIELD;
  if (!strcmp(s, "unsigned char")) return gc::DT_UNSIGNED_CHAR;
  if (!strcmp(s, "signed char"))   return gc::DT_SIGNED_CHAR;
  if (!strcmp(s, "unsigned int"))  return gc::DT_UNSIGNED_INT;
  if (!strcmp(s, "signed int"))    return gc::DT_SIGNED_INT;
  if (!strcmp(s, "unsigned long")) return gc::DT_UNSIGNED_LONG;
  return gc::DT_SIGNED_LONG;
}

static bool isGaugePid(uint16_t pid)
{
  for (uint16_t g : GAUGE_PIDS)
    if (g == pid)
      return true;
  return false;
}

// Индекс PID в таблице или -1. Таблица отсортирована по возрастанию (проверяется в init).
static int findTableIndex(uint16_t pid)
{
  if (tableSorted)
  {
    int lo = 0, hi = (int)B48_PID_DATA_DATA_COUNT - 1;
    while (lo <= hi)
    {
      int mid = (lo + hi) / 2;
      uint16_t v = (uint16_t)b48_pid_data_data[mid].pid;
      if (v == pid)
        return mid;
      if (v < pid)
        lo = mid + 1;
      else
        hi = mid - 1;
    }
    return -1;
  }
  for (int i = 0; i < (int)B48_PID_DATA_DATA_COUNT; i++)
    if ((uint16_t)b48_pid_data_data[i].pid == pid)
      return i;
  return -1;
}

// Правка из настроек важнее строки таблицы
static int findEntryIndex(uint16_t pid)
{
  const gc::Settings &s = deviceSettings();
  for (uint8_t i = 0; i < s.overrideCount; i++)
    if (s.overrides[i].pid == pid)
      return B48_PID_DATA_DATA_COUNT + i;
  return findTableIndex(pid);
}

static bmw_pid_entry entryAt(int i)
{
  if (i < (int)B48_PID_DATA_DATA_COUNT)
    return b48_pid_data_data[i];
  const gc::PidOverride &o = deviceSettings().overrides[i - B48_PID_DATA_DATA_COUNT];
  return {o.pid, "", o.units, o.dataType, o.multiply, o.divide, o.add, o.label, o.decimals};
}

bool pidKnown(uint16_t pid, const gc::Settings &s)
{
  for (uint8_t i = 0; i < s.overrideCount; i++)
    if (s.overrides[i].pid == pid)
      return true;
  return findTableIndex(pid) >= 0;
}

OBDParameter *findParamByPid(uint16_t pid)
{
  int i = findEntryIndex(pid);
  if (i < 0 || slotOf[i] == 0xFF)
    return nullptr;
  return &params[slotOf[i]];
}

OBDParameter *trackParam(uint16_t pid)
{
  int i = findEntryIndex(pid);
  if (i < 0)
    return nullptr;
  if (slotOf[i] != 0xFF)
    return &params[slotOf[i]];
  if (trackedCount >= MAX_TRACKED_PARAMS)
  {
    LOGE("PID", "tracked PID slots exhausted (%u), PID %04X not tracked", (unsigned)MAX_TRACKED_PARAMS, pid);
    return nullptr;
  }

  const bmw_pid_entry e = entryAt(i); // строки внутри живут во флеше или в настройках
  OBDParameter &p = params[trackedCount];
  p.pid          = pid;
  p.label        = e.label;
  p.units        = e.units;
  p.dataType     = parseDataTypeStr(e.data_type);
  p.decimals     = e.decimals;
  p.gauge        = isGaugePid(pid);
  p.multiply     = (float)e.multiply;
  p.divide       = (float)e.divide;
  p.add          = (float)e.add;
  // кэш атмосферы и битовые поля — без сглаживания
  p.smoothTauMs  = (pid == AMBIENT_PID || p.dataType == gc::DT_BITFIELD) ? 0 : SMOOTH_TAU_MS;
  p.hasValue     = false;
  p.value        = 0;
  p.raw          = 0;
  p.lastUpdateMs = 0;
  p.okCount = p.missCount = 0;
  p.lastReqMs    = 0;
  slotOf[i] = trackedCount++;
  if (pid == AMBIENT_PID)
    ambientParam = &p;
  return &p;
}

uint8_t trackedParamCount() { return trackedCount; }
OBDParameter *trackedParamAt(uint8_t index) { return index < trackedCount ? &params[index] : nullptr; }

void initObdDatabase()
{
  for (uint16_t i = 1; i < B48_PID_DATA_DATA_COUNT; i++)
    if (b48_pid_data_data[i].pid <= b48_pid_data_data[i - 1].pid)
    {
      tableSorted = false;
      LOGW("PID", "PID table is not sorted at index %u: falling back to linear search", i);
      break;
    }

  memset(slotOf, 0xFF, sizeof(slotOf));
  trackedCount = 0;
  ambientParam = nullptr;

  // PID всех страниц всех профилей
  for (uint8_t pi = 0; pi < totalProfiles; pi++)
    for (uint8_t pg = 0; pg < profiles[pi].pageCount; pg++)
    {
      const DisplayPage &page = profiles[pi].pages[pg];
      for (uint8_t k = 0; k < MAX_PIDS_PER_PAGE; k++)
      {
        if (page.paramPids[k] && !trackParam(page.paramPids[k]))
          LOGW("PID", "profile '%s' page '%s': PID %04X is not in the table", profiles[pi].name, page.label, page.paramPids[k]);
        if (page.oledPids[k])
          trackParam(page.oledPids[k]);
      }
    }

  for (uint8_t i = 0; i < deviceSettings().log.count; i++) // PID журнала
    trackParam(deviceSettings().log.pids[i]);
  trackParam(AMBIENT_PID);
  trackParam(SPEED_PID);
  trackParam(RPM_PID);
  LOGI("PID", "table=%u PIDs, tracked=%u (of %u slots), %u B RAM", (unsigned)B48_PID_DATA_DATA_COUNT,
       (unsigned)trackedCount, (unsigned)MAX_TRACKED_PARAMS, (unsigned)sizeof(params));
}

void paramClear(OBDParameter &p) { p.hasValue = false; }

uint32_t paramAgeMs(const OBDParameter &p, uint32_t nowMs)
{
  return p.hasValue ? (uint32_t)(nowMs - p.lastUpdateMs) : 0xFFFFFFFFu;
}

void paramApplyValue(OBDParameter &p, float newVal, uint32_t nowMs)
{
  p.raw = newVal;
  if (p.hasValue)
    p.value = gc::smoothStep(p.value, newVal, (uint32_t)(nowMs - p.lastUpdateMs), p.smoothTauMs);
  else
    p.value = newVal;
  p.hasValue = true;
  p.lastUpdateMs = nowMs;
}

// Значение для показа: для gauge-PID вычитается атмосферное давление (если оно уже получено)
float paramDisplayValue(const OBDParameter &param, bool smoothed)
{
  const float value = smoothed ? param.value : param.raw;
  if (!param.gauge)
    return value;
  if (!ambientParam)
    ambientParam = findParamByPid(AMBIENT_PID);
  if (!ambientParam || !ambientParam->hasValue)
    return value;
  return value - ambientParam->value;
}

bool pidDidLookup(uint16_t did, gc::DidInfo *out, void *)
{
  const OBDParameter *p = findParamByPid(did);
  if (!p)
    return false;
  out->len = gc::dataLength(p->dataType);
  out->isSigned = gc::dataIsSigned(p->dataType);
  return true;
}
