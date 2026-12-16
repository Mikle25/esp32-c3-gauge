#include "obd/engine_state.h"
#include "config/obd_config.h"
#include "obd/obd_poller.h"
#include "obd/pid_database.h"

void engineStateInit() { pollerAddWatch(RPM_PID, ENGINE_RPM_POLL_MS); }

static uint32_t offSinceMs = 0; // 0 — не заглушен

static EngineState classify(uint32_t nowMs)
{
  const OBDParameter *p = findParamByPid(RPM_PID);
  if (!p || !p->hasValue || paramAgeMs(*p, nowMs) > ENGINE_RPM_MAX_AGE_MS)
    return ENGINE_UNKNOWN;
  if (p->value >= ENGINE_RUNNING_RPM)
    return ENGINE_RUNNING;
  if (p->value < ENGINE_OFF_RPM)
    return ENGINE_OFF;
  return ENGINE_UNKNOWN; // 100..300 об/мин — проворот стартером или остановка, не решаем
}

EngineState engineState(uint32_t nowMs)
{
  EngineState st = classify(nowMs);
  if (st == ENGINE_OFF)
  {
    if (offSinceMs == 0)
      offSinceMs = nowMs ? nowMs : 1;
  }
  else
    offSinceMs = 0;
  return st;
}

uint32_t engineOffForMs(uint32_t nowMs) { return offSinceMs ? nowMs - offSinceMs : 0; }
