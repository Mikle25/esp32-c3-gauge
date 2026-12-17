#pragma once
#include <stddef.h>
#include <stdint.h>
#include "gauge_core/health_engine.h"

namespace gc
{
// Накопитель min/max/среднее без хранения выборки
struct RunningStat
{
    uint32_t n;
    float min;
    float max;
    float mean;

    RunningStat() : n(0), min(0), max(0), mean(0) {}
    void reset() { n = 0; min = max = mean = 0; }
    void add(float v)
    {
        if (n == 0)
            min = max = mean = v;
        else
        {
            if (v < min) min = v;
            if (v > max) max = v;
            mean += (v - mean) / (float)(n + 1);
        }
        n++;
    }
};

struct TripPidStat
{
    const char *name;
    uint16_t pid;
    RunningStat stat;
};

struct TripAlertStat
{
    const char *id;
    Severity peak;
    uint16_t raised;
    float peakMetric;
};

struct TripInfo
{
    uint32_t id;
    uint32_t durationS;
    uint32_t sampleCount; // строк в CSV
    bool finished;
};

// Сводка поездки в JSON. Возвращает длину строки; 0 — буфер мал.
size_t buildTripSummaryJson(char *buf, size_t cap, const TripInfo &info, const TripPidStat *pids, size_t nPids,
                            const TripAlertStat *alerts, size_t nAlerts);
} // namespace gc
