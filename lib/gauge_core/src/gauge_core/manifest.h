#pragma once
#include <stddef.h>

// Манифест обновлений: по версии на строку ("1.2.0"), новые сверху.
namespace gc
{
constexpr size_t VERSION_LEN = 16; // с завершающим нулём

// Возвращает число разобранных версий. Строки не из цифр и точек (или слишком длинные) пропускаются.
size_t parseManifest(const char *text, char out[][VERSION_LEN], size_t maxVersions);
}
