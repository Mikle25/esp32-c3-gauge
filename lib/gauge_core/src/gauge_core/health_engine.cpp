#include "gauge_core/health_engine.h"
#include <math.h>

namespace gc
{
// определения статических констант (нужны, если их адрес/ссылка где-то используются)
const size_t HealthEngine::kMaxRules;
const size_t HealthEngine::kEventCap;
const uint32_t HealthEngine::kStaleClearMs;
const uint32_t HealthEngine::kDefaultMaxAgeMs;

void HealthEngine::begin(const HealthRule *rules, size_t n, ValueFn fn, void *ctx)
{
    rules_ = rules;
    n_ = n > kMaxRules ? kMaxRules : n;
    fn_ = fn;
    ctx_ = ctx;
    eventSeq_ = 0;
    for (size_t i = 0; i < kMaxRules; i++)
    {
        RuleState &s = st_[i];
        s.sev = s.pending = SEV_OK;
        s.pendingSince = s.sinceMs = 0;
        s.metricOk = s.stale = false;
        s.metric = 0;
        s.peak = SEV_OK;
        s.peakMetric = 0;
        s.raised = 0;
    }
}

void HealthEngine::resetStats()
{
    for (size_t i = 0; i < n_; i++)
    {
        st_[i].peak = st_[i].sev;
        st_[i].peakMetric = st_[i].metric;
        st_[i].raised = 0;
    }
}

// Правило видит PID устаревшим, если значения нет или оно старше maxAge
HealthEngine::MetricState HealthEngine::computeMetric(const HealthRule &r, float *metric) const
{
    const uint32_t maxAge = r.maxAgeMs ? r.maxAgeMs : kDefaultMaxAgeMs;
    float a = 0, b = 0;
    uint32_t age = 0;

    if (r.gatePid != 0)
    {
        float g = 0;
        if (!fn_(r.gatePid, &g, &age, ctx_) || age > maxAge)
            return M_STALE;
        if (g < r.gateMin)
            return M_GATED;
    }

    if (!fn_(r.pid, &a, &age, ctx_) || age > maxAge)
        return M_STALE;

    switch (r.kind)
    {
    case RULE_ABOVE:
    case RULE_BELOW:
        *metric = a;
        break;
    case RULE_ABS_DEV:
        *metric = fabsf(a - r.center);
        break;
    case RULE_ABS_DIFF:
        if (!fn_(r.pidB, &b, &age, ctx_) || age > maxAge)
            return M_STALE;
        *metric = fabsf(a - b);
        break;
    }
    return M_OK;
}

// Порог пересечён? margin > 0 ослабляет порог (чтобы уже включённый уровень не дребезжал)
static bool beyond(const HealthRule &r, float x, float thr, float margin)
{
    if (r.kind == RULE_BELOW)
        return x <= thr + margin;
    return x >= thr - margin;
}

Severity HealthEngine::levelFor(const HealthRule &r, float x, Severity current)
{
    const float mCrit = (current >= SEV_CRIT) ? r.hyst : 0.0f;
    const float mWarn = (current >= SEV_WARN) ? r.hyst : 0.0f;
    if (beyond(r, x, r.crit, mCrit))
        return SEV_CRIT;
    if (beyond(r, x, r.warn, mWarn))
        return SEV_WARN;
    return SEV_OK;
}

void HealthEngine::apply(size_t i, Severity to, uint32_t nowMs)
{
    RuleState &s = st_[i];
    HealthEvent &e = events_[eventSeq_ % kEventCap];
    e.atMs = nowMs;
    e.rule = (uint8_t)i;
    e.from = s.sev;
    e.to = to;
    e.metric = s.metric;
    eventSeq_++;

    if (to > s.sev)
        s.raised++;
    s.sev = to;
    s.sinceMs = nowMs;
    if (to > s.peak)
    {
        s.peak = to;
        s.peakMetric = s.metric;
    }
}

void HealthEngine::update(uint32_t nowMs)
{
    if (!fn_)
        return;

    for (size_t i = 0; i < n_; i++)
    {
        const HealthRule &r = rules_[i];
        RuleState &s = st_[i];
        if (!r.enabled)
            continue;

        float x = 0;
        MetricState ms = computeMetric(r, &x);
        s.metricOk = (ms == M_OK);
        s.stale = (ms == M_STALE);

        Severity target;
        uint32_t clearNeed = r.clearMs;
        if (ms == M_OK)
        {
            s.metric = x;
            target = levelFor(r, x, s.sev);
        }
        else
        {
            target = SEV_OK;
            if (ms == M_STALE && clearNeed < kStaleClearMs)
                clearNeed = kStaleClearMs;
        }

        if (target == s.sev)
        {
            s.pending = s.sev;
            s.pendingSince = nowMs;
            // пик обновляем и пока уровень не меняется
            if (s.sev != SEV_OK && ms == M_OK)
            {
                bool worse = (r.kind == RULE_BELOW) ? (x < s.peakMetric) : (x > s.peakMetric);
                if (s.sev == s.peak && worse)
                    s.peakMetric = x;
            }
            continue;
        }

        if (s.pending != target)
        {
            s.pending = target;
            s.pendingSince = nowMs;
        }
        const uint32_t need = (target > s.sev) ? r.holdMs : clearNeed;
        if ((uint32_t)(nowMs - s.pendingSince) >= need)
            apply(i, target, nowMs);
    }
}

Severity HealthEngine::worst() const
{
    Severity w = SEV_OK;
    for (size_t i = 0; i < n_; i++)
        if (st_[i].sev > w)
            w = st_[i].sev;
    return w;
}

size_t HealthEngine::activeAlerts(ActiveAlert *out, size_t max) const
{
    size_t k = 0;
    for (size_t i = 0; i < n_ && k < max; i++)
    {
        if (st_[i].sev == SEV_OK)
            continue;
        ActiveAlert a;
        a.rule = (uint8_t)i;
        a.sev = st_[i].sev;
        a.metric = st_[i].metric;
        a.sinceMs = st_[i].sinceMs;

        // вставка с сортировкой: CRIT раньше WARN, новее раньше старше
        size_t j = k++;
        while (j > 0)
        {
            const ActiveAlert &p = out[j - 1];
            bool before = (a.sev > p.sev) || (a.sev == p.sev && (int32_t)(a.sinceMs - p.sinceMs) > 0);
            if (!before)
                break;
            out[j] = out[j - 1];
            j--;
        }
        out[j] = a;
    }
    return k;
}

bool HealthEngine::eventAt(uint32_t seq, HealthEvent *out) const
{
    if (seq >= eventSeq_ || eventSeq_ - seq > kEventCap)
        return false;
    *out = events_[seq % kEventCap];
    return true;
}
} // namespace gc
