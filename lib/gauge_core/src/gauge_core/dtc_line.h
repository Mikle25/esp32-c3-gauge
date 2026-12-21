#pragma once
#include <stddef.h>
#include <stdint.h>

namespace gc
{
// Строка словаря ошибок "XXXXXX текст" (6 hex — три байта кода), строки идут по возрастанию кода.
// > 0 — это наш код, текст записан в out; 0 — код меньше искомого, читать дальше;
// < 0 — код уже больше искомого или строка испорчена: дальше искать незачем.
int matchDtcLine(const char *line, uint32_t code, char *out, size_t cap);
}
