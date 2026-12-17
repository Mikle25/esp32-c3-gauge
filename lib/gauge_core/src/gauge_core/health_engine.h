#pragma once
#include <stddef.h>
#include <stdint.h>

namespace gc
{
// Движок правил здоровья: детерминированные пороги + длительность + гистерезис.
// Ничего не знает про Arduino и BLE: значения берёт через ValueFn, время получает параметром.

enum Severity : uint8_t
{
    SEV_OK = 0,
    SEV_WARN = 1,
    SEV_CRIT = 2
};

enum RuleKind : uint8_t
{
    RULE_ABOVE,    // метрика = значение pid;       тревога при >= порога
    RULE_BELOW,    // метрика = значение pid;       тревога при <= порога (warn > crit)
    RULE_ABS_DEV,  // метрика = |pid - center|;     тревога при >= порога
    RULE_ABS_DIFF  // метрика = |pid - pidB|;       тревога при >= порога
};

// «Нет предела»: подставляйте в crit, если критического уровня у правила нет
static const float kNoLimitHigh = 3.0e38f;
static const float kNoLimitLow = -3.0e38f;

struct HealthRule
{
    const char *id;     // стабильный короткий идентификатор для логов ("coolant_hot")
    const char *title;  // заголовок на дисплее (до ~12 символов)
    const char *hint;   // что проверить (до ~40 символов)
    RuleKind kind;
    uint16_t pid;
    uint16_t pidB;      // только RULE_ABS_DIFF
    float center;       // только RULE_ABS_DEV
    float warn;
    float crit;
    float hyst;         // запас возврата: уровень держится, пока метрика не отошла от порога на hyst
    uint32_t holdMs;    // условие должно выполняться столько, чтобы тревога включилась
    uint32_t clearMs;   // и столько не выполняться, чтобы выключилась
    uint32_t pollMs;    // желаемый период опроса PID (для списка наблюдения)
    uint32_t maxAgeMs;  // старше — данные считаются устаревшими (0 = 10 с)
    uint16_t gatePid;   // 0 = без условия; иначе правило работает, только если значение gatePid >= gateMin
    float gateMin;
    bool enabled;
};

typedef bool (*ValueFn)(uint16_t pid, float *value, uint32_t *ageMs, void *ctx);

struct HealthEvent
{
    uint32_t atMs;
    uint8_t rule;
    Severity from;
    Severity to;
    float metric;
};

struct ActiveAlert
{
    uint8_t rule;
    Severity sev;
    float metric;
    uint32_t sinceMs;
};

class HealthEngine
{
public:
    static const size_t kMaxRules = 24;
    static const size_t kEventCap = 16;
    static const uint32_t kStaleClearMs = 15000; // устаревшие данные снимают тревогу не раньше, чем через это время
    static const uint32_t kDefaultMaxAgeMs = 10000;

    HealthEngine() : rules_(nullptr), n_(0), fn_(nullptr), ctx_(nullptr), eventSeq_(0) {}

    void begin(const HealthRule *rules, size_t n, ValueFn fn, void *ctx);
    void update(uint32_t nowMs);

    size_t ruleCount() const { return n_; }
    const HealthRule &rule(size_t i) const { return rules_[i]; }
    Severity severity(size_t i) const { return st_[i].sev; }
    bool metricValid(size_t i) const { return st_[i].metricOk; }
    float metric(size_t i) const { return st_[i].metric; }
    bool stale(size_t i) const { return st_[i].stale; }

    Severity worst() const;
    // Активные тревоги: сначала CRIT, внутри уровня — самые свежие
    size_t activeAlerts(ActiveAlert *out, size_t max) const;

    // Журнал событий: seq растёт на 1 с каждым событием; eventAt(seq) доступен для последних kEventCap
    uint32_t eventSeq() const { return eventSeq_; }
    bool eventAt(uint32_t seq, HealthEvent *out) const;

    // Статистика с начала поездки
    Severity peak(size_t i) const { return st_[i].peak; }
    float peakMetric(size_t i) const { return st_[i].peakMetric; }
    uint16_t raisedCount(size_t i) const { return st_[i].raised; }
    void resetStats();

private:
    enum MetricState : uint8_t { M_OK, M_STALE, M_GATED };

    struct RuleState
    {
        Severity sev;
        Severity pending;
        uint32_t pendingSince;
        uint32_t sinceMs;
        bool metricOk;
        bool stale;
        float metric;
        Severity peak;
        float peakMetric;
        uint16_t raised;
    };

    MetricState computeMetric(const HealthRule &r, float *metric) const;
    static Severity levelFor(const HealthRule &r, float x, Severity current);
    void apply(size_t i, Severity to, uint32_t nowMs);

    const HealthRule *rules_;
    size_t n_;
    ValueFn fn_;
    void *ctx_;
    RuleState st_[kMaxRules];
    HealthEvent events_[kEventCap];
    uint32_t eventSeq_;
};
} // namespace gc
