#include "gauge_core/dtc_line.h"
#include <string.h>

namespace gc
{
int matchDtcLine(const char *line, uint32_t code, char *out, size_t cap)
{
    uint32_t value = 0;
    for (int i = 0; i < 6; i++)
    {
        const char c = line[i];
        uint32_t digit;
        if (c >= '0' && c <= '9')
            digit = (uint32_t)(c - '0');
        else if (c >= 'A' && c <= 'F')
            digit = (uint32_t)(c - 'A' + 10);
        else
            return -1;
        value = (value << 4) | digit;
    }
    if (line[6] != ' ' || cap == 0)
        return -1;
    if (value != code)
        return value < code ? 0 : -1;
    strncpy(out, line + 7, cap - 1);
    out[cap - 1] = '\0';
    out[strcspn(out, "\r\n")] = '\0';
    return 1;
}
}
