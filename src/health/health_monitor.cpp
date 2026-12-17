#include "hal/log.h"
#include "health/health_monitor.h"
#include "config/timing_config.h"
#include "obd/obd_poller.h"
#include "obd/pid_database.h"

static gc::HealthEngine engine;
static uint32_t lastTickMs = 0;

static uint32_t eventCursor = 0; // событий журнала уже обработано монитором (лог + баннер)
static uint32_t bannerUntilMs = 0;
static bool bannerActive = false;
static uint8_t bannerRule = 0;
static gc::Severity bannerSev = gc::SEV_OK;
static float bannerMetric = 0;

static bool valueFn(uint16_t pid, float *value, uint32_t *ageMs, void *)
{
  const OBDParameter *p = findParamByPid(pid);
  if (!p || !p->hasValue)
    return false;
  *value = paramDisplayValue(*p);
  *ageMs = paramAgeMs(*p, millis());
  return true;
}

static void watchPid(uint16_t pid, uint32_t periodMs)
{
  if (pid != 0)
    pollerAddWatch(pid, periodMs);
}

void healthInit()
{
  engine.begin(HEALTH_RULES, HEALTH_RULE_COUNT, valueFn, nullptr);
  if (HEALTH_RULE_COUNT > gc::HealthEngine::kMaxRules)
    LOGE("HEALTH", "too many rules: %u > %u, extra rules are ignored", (unsigned)HEALTH_RULE_COUNT,
         (unsigned)gc::HealthEngine::kMaxRules);

  unsigned enabled = 0;
  for (size_t i = 0; i < engine.ruleCount(); i++)
  {
    const gc::HealthRule &r = engine.rule(i);
    if (!r.enabled)
      continue;
    enabled++;
    watchPid(r.pid, r.pollMs);
    if (r.kind == gc::RULE_ABS_DIFF)
      watchPid(r.pidB, r.pollMs);
    watchPid(r.gatePid, 3000);
  }
  LOGI("HEALTH", "%u rules (%u enabled)", (unsigned)engine.ruleCount(), enabled);
}

const gc::HealthEngine &healthEngine() { return engine; }
gc::Severity healthWorst() { return engine.worst(); }
size_t healthActiveAlerts(gc::ActiveAlert *out, size_t max) { return engine.activeAlerts(out, max); }
void healthResetStats() { engine.resetStats(); }

static const char *sevName(gc::Severity s) { return s == gc::SEV_CRIT ? "CRIT" : (s == gc::SEV_WARN ? "WARN" : "OK"); }

static void consumeEvents(uint32_t nowMs)
{
  uint32_t seq = engine.eventSeq();
  if (seq - eventCursor > gc::HealthEngine::kEventCap) // журнал успел переписаться
    eventCursor = seq - gc::HealthEngine::kEventCap;

  for (; eventCursor < seq; eventCursor++)
  {
    gc::HealthEvent ev;
    if (!engine.eventAt(eventCursor, &ev))
      continue;
    const gc::HealthRule &r = engine.rule(ev.rule);
    LOGW("HEALTH", "%s: %s -> %s (value %.2f) %s", r.id, sevName(ev.from), sevName(ev.to), ev.metric, r.hint);

    if (ev.to > ev.from && ev.to >= gc::SEV_WARN)
    {
      bannerActive = true;
      bannerRule = ev.rule;
      bannerSev = ev.to;
      bannerMetric = ev.metric;
      bannerUntilMs = nowMs + (ev.to == gc::SEV_CRIT ? ALERT_SPLASH_CRIT_MS : ALERT_SPLASH_WARN_MS);
    }
    else if (ev.to == gc::SEV_OK && bannerActive && bannerRule == ev.rule)
      bannerActive = false;
  }
}

void healthTick(uint32_t nowMs)
{
  if (nowMs - lastTickMs < HEALTH_TICK_MS)
    return;
  lastTickMs = nowMs;
  engine.update(nowMs);
  consumeEvents(nowMs);
  if (bannerActive && (int32_t)(nowMs - bannerUntilMs) >= 0)
    bannerActive = false;
}

HealthBanner healthBanner(uint32_t nowMs)
{
  HealthBanner b;
  b.show = bannerActive && (int32_t)(nowMs - bannerUntilMs) < 0;
  b.sev = bannerSev;
  b.title = b.show ? engine.rule(bannerRule).title : "";
  b.hint = b.show ? engine.rule(bannerRule).hint : "";
  b.metric = bannerMetric;
  return b;
}

void healthPrintStatus(Print &out)
{
  out.printf("health: %u rules, worst=%s\n", (unsigned)engine.ruleCount(), sevName(engine.worst()));
  for (size_t i = 0; i < engine.ruleCount(); i++)
  {
    const gc::HealthRule &r = engine.rule(i);
    out.printf("  %-12s %-4s ", r.id, r.enabled ? sevName(engine.severity(i)) : "off");
    if (!r.enabled)
      out.printf("(disabled)");
    else if (engine.metricValid(i))
      out.printf("metric=%.3f (warn %.2f crit %.2f)", engine.metric(i), r.warn, r.crit);
    else
      out.printf(engine.stale(i) ? "no fresh data" : "idle (gate closed)");
    out.printf("  peak=%s raised=%u\n", sevName(engine.peak(i)), (unsigned)engine.raisedCount(i));
  }
}

size_t healthListCount()
{
  size_t n = 0;
  for (size_t i = 0; i < engine.ruleCount(); i++)
    if (engine.rule(i).enabled)
      n++;
  return n;
}

size_t healthListRule(size_t k)
{
  for (size_t i = 0; i < engine.ruleCount(); i++)
    if (engine.rule(i).enabled && k-- == 0)
      return i;
  return 0;
}
