#pragma once
#include <math.h>
#include <stdint.h>

namespace gc
{
// Экспоненциальное сглаживание с постоянной времени tau (мс), не зависящее от частоты опроса:
// alpha = 1 - exp(-dt/tau). При tau == 0 сглаживания нет.
inline float smoothStep(float prev, float next, uint32_t dtMs, uint32_t tauMs)
{
    if (tauMs == 0)
        return next;
    if (dtMs == 0)
        return prev;
    float alpha = 1.0f - expf(-(float)dtMs / (float)tauMs);
    return prev + alpha * (next - prev);
}
} // namespace gc
