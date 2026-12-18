#include "gauge_core/csv_row.h"
#include <stdio.h>

namespace gc
{
size_t csvRow(char *buf, size_t cap, uint32_t timeMs, const float *values, const bool *have, size_t n)
{
    size_t len = 0;
    int w = snprintf(buf, cap, "%lu", (unsigned long)timeMs);
    if (w < 0 || (size_t)w >= cap)
        return 0;
    len = (size_t)w;
    for (size_t i = 0; i < n; i++)
    {
        w = have[i] ? snprintf(buf + len, cap - len, ",%.2f", (double)values[i]) : snprintf(buf + len, cap - len, ",");
        if (w < 0 || (size_t)w >= cap - len)
            return 0;
        len += (size_t)w;
    }
    if (len + 2 > cap)
        return 0;
    buf[len++] = '\n';
    buf[len] = '\0';
    return len;
}
}
