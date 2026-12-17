#pragma once
#include <stddef.h>
#include <stdint.h>

// Журнал поездок (LittleFS на разделе spiffs). Только числа, без VIN и координат.
//
// Для каждой поездки пишутся два файла:
//   /trips/tNNNN.csv   — строка раз в TRIP_SAMPLE_MS по PID из TRIP_PIDS (пусто — нет свежих данных)
//   /trips/tNNNN.json  — сводка (min/max/avg по PID, тревоги); обновляется во время поездки и в конце

struct TripPidDef
{
    const char *name;   // заголовок столбца и ключ в JSON
    uint16_t pid;
    uint32_t pollMs;    // как часто опрашивать, если PID нет на открытой странице
};

// Эти PID автоматически попадают в список наблюдения (опрашиваются независимо от открытой страницы).
// Каждый PID — лишний запрос к ЭБУ; 9 PID с такими периодами дают ~1 запрос/с.
constexpr TripPidDef TRIP_PIDS[] = {
    {"rpm",     0x4807, 3000},
    {"speed",   0x4AB1, 3000},
    {"coolant", 0x4300, 2000},
    {"oil",     0x5822, 2000},
    {"trans",   0x4650, 5000},
    {"batt",    0x586A, 5000},
    {"mix",     0x4A9D, 5000},
    {"lad1",    0x5807, 5000},
    {"iat",     0x580F, 10000},
};
constexpr size_t TRIP_PID_COUNT = sizeof(TRIP_PIDS) / sizeof(TRIP_PIDS[0]);

constexpr unsigned long TRIP_STAT_MS          = 1000;               // период накопления min/max/avg
constexpr unsigned long TRIP_SAMPLE_MS        = 10UL * 1000UL;      // период строк CSV
constexpr unsigned long TRIP_FLUSH_MS         = 5UL * 60UL * 1000UL;     // как часто сбрасывать буфер CSV во флеш
constexpr unsigned long TRIP_SUMMARY_MS       = 5UL * 60UL * 1000UL; // как часто переписывать сводку (защита от обесточивания)
constexpr unsigned long TRIP_END_AFTER_MS     = 2UL * 60UL * 1000UL; // двигатель заглушен / связи нет столько — поездка закончена
constexpr uint32_t      TRIP_MIN_KEEP_S       = 60;                 // более короткие поездки удаляются
constexpr uint32_t      TRIP_MAX_BYTES        = 384UL * 1024UL;     // общий лимит журнала; старые поездки удаляются первыми
constexpr uint32_t      TRIP_MIN_FREE_BYTES   = 64UL * 1024UL;      // минимум свободного места на разделе
