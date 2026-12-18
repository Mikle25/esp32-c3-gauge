#pragma once
#include <stddef.h>
#include <stdint.h>

namespace gc
{
// Строка журнала: "время_мс,значение,..." и перевод строки. Нет данных — пустая ячейка.
// Возвращает длину; 0 — строка не поместилась в cap (в buf ничего не оставлено).
size_t csvRow(char *buf, size_t cap, uint32_t timeMs, const float *values, const bool *have, size_t n);
}
