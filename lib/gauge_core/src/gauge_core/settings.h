#pragma once
#include <stddef.h>
#include <stdint.h>

// Настройки прибора (профили и страницы) и их разбор из JSON.
namespace gc
{
constexpr uint32_t SETTINGS_SCHEMA_VERSION = 1;
constexpr uint8_t PAGE_PIDS = 4;
constexpr uint8_t MAX_PROFILES = 4;
constexpr uint8_t MAX_PAGES = 12;
constexpr uint8_t PROFILE_NAME_LEN = 16; // с завершающим нулём
constexpr uint8_t PAGE_LABEL_LEN = 32;
// Разных PID на всех страницах: слоты значений общие с тревогами и журналом
constexpr uint8_t MAX_SETTINGS_PIDS = 40;

// Страница = до PAGE_PIDS значений на одном экране, 0x0000 = пусто
struct Page
{
    char label[PAGE_LABEL_LEN];
    uint16_t paramPids[PAGE_PIDS];  // порядок опроса
    uint16_t oledPids[PAGE_PIDS];   // порядок на экране; [0] == 0 — как paramPids
    uint16_t hideLabels[PAGE_PIDS]; // у этих PID подпись не показывается
};

struct Profile
{
    char name[PROFILE_NAME_LEN];
    Page pages[MAX_PAGES];
    uint8_t pageCount;
};

struct Settings
{
    uint32_t revision;
    uint8_t profileCount;
    Profile profiles[MAX_PROFILES];
};

// false — настройки не приняты (битый JSON, чужая версия, выход за пределы); тогда profileCount == 0.
bool parseSettings(const char *json, size_t len, Settings &out);
} // namespace gc
