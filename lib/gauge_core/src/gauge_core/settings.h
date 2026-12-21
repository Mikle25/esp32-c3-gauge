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
constexpr uint8_t MAX_PID_OVERRIDES = 40; // правки и описания из каталога мотора
constexpr uint8_t MAX_LOG_PIDS = 8;
constexpr uint32_t MIN_LOG_INTERVAL_MS = 200;
constexpr uint32_t MAX_LOG_INTERVAL_MS = 60000;
// Расчёт, а не замер: запрос к машине ~250 мс и несёт 2 PID; один запрос на цикл оставлен тревогам
constexpr uint32_t LOG_MS_PER_REQUEST = 250;
constexpr uint32_t DEFAULT_LOG_INTERVAL_MS = 1500;
constexpr uint16_t DEFAULT_LOG_PIDS[] = {0x4807, 0x4AB1, 0x4300, 0x5822, 0x4650, 0x586A, 0x4A9D, 0x5807};
constexpr uint8_t PID_LABEL_LEN = 6;
constexpr uint8_t PID_UNITS_LEN = 11;
constexpr uint8_t PID_TYPE_LEN = 14; // "unsigned long"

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

// Своя версия параметра из таблицы прошивки или новый параметр
struct PidOverride
{
    uint16_t pid;
    char label[PID_LABEL_LEN];
    char units[PID_UNITS_LEN];
    char dataType[PID_TYPE_LEN];
    float multiply, divide, add;
    uint8_t decimals;
};

// Что писать по RECORD
struct LogConfig
{
    uint16_t pids[MAX_LOG_PIDS];
    uint8_t count;
    uint32_t intervalMs;
};

struct Settings
{
    LogConfig log;
    PidOverride overrides[MAX_PID_OVERRIDES];
    uint8_t overrideCount;
    uint32_t revision;
    uint8_t profileCount;
    Profile profiles[MAX_PROFILES];
};

// Самый частый допустимый интервал записи для n параметров
inline uint32_t minLogInterval(uint8_t n)
{
    const uint32_t ms = ((uint32_t)((n + 1) / 2) + 1) * LOG_MS_PER_REQUEST;
    return ms < MIN_LOG_INTERVAL_MS ? MIN_LOG_INTERVAL_MS : ms;
}

// false — настройки не приняты (битый JSON, чужая версия, выход за пределы); тогда profileCount == 0.
bool parseSettings(const char *json, size_t len, Settings &out);
} // namespace gc
