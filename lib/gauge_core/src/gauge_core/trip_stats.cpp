#include "gauge_core/trip_stats.h"
#include <stdarg.h>
#include <stdio.h>

namespace gc
{
namespace
{
struct Out
{
    char *buf;
    size_t cap;
    size_t len;
    bool ok;

    __attribute__((format(printf, 2, 3))) void put(const char *fmt, ...)
    {
        if (!ok)
            return;
        va_list ap;
        va_start(ap, fmt);
        int n = vsnprintf(buf + len, cap - len, fmt, ap);
        va_end(ap);
        if (n < 0 || (size_t)n >= cap - len)
            ok = false;
        else
            len += (size_t)n;
    }
};

const char *sevName(Severity s)
{
    return s == SEV_CRIT ? "crit" : (s == SEV_WARN ? "warn" : "ok");
}
} // namespace

size_t buildTripSummaryJson(char *buf, size_t cap, const TripInfo &info, const TripPidStat *pids, size_t nPids,
                            const TripAlertStat *alerts, size_t nAlerts)
{
    if (!buf || cap == 0)
        return 0;
    Out o = {buf, cap, 0, true};
    o.put("{\"trip\":%lu,\"duration_s\":%lu,\"samples\":%lu,\"finished\":%s,\"pids\":{", (unsigned long)info.id,
          (unsigned long)info.durationS, (unsigned long)info.sampleCount, info.finished ? "true" : "false");

    bool first = true;
    for (size_t i = 0; i < nPids; i++)
    {
        const RunningStat &s = pids[i].stat;
        if (s.n == 0)
            continue; // PID не опрашивался — не засоряем сводку
        o.put("%s\"%s\":{\"pid\":\"%04X\",\"n\":%lu,\"min\":%.2f,\"max\":%.2f,\"avg\":%.2f}", first ? "" : ",",
              pids[i].name, (unsigned)pids[i].pid, (unsigned long)s.n, (double)s.min, (double)s.max, (double)s.mean);
        first = false;
    }

    o.put("},\"alerts\":[");
    first = true;
    for (size_t i = 0; i < nAlerts; i++)
    {
        if (alerts[i].raised == 0 && alerts[i].peak == SEV_OK)
            continue;
        o.put("%s{\"id\":\"%s\",\"peak\":\"%s\",\"raised\":%u,\"peak_value\":%.2f}", first ? "" : ",", alerts[i].id,
              sevName(alerts[i].peak), (unsigned)alerts[i].raised, (double)alerts[i].peakMetric);
        first = false;
    }
    o.put("]}");
    return o.ok ? o.len : 0;
}
} // namespace gc
