#pragma once
#include <stddef.h>
#include <stdint.h>

// Журнал записи (LittleFS на разделе spiffs). Только числа, без VIN и координат.
//
// Для каждой записи пишутся два файла:
//   /trips/tNNNN.csv   — строка раз в log.intervalMs по PID из настроек (пусто — нет свежих данных)
//   /trips/tNNNN.json  — сводка (min/max/avg по PID, тревоги); обновляется во время записи и в конце

constexpr unsigned long TRIP_STAT_MS          = 1000;               // период накопления min/max/avg
constexpr unsigned long TRIP_FLUSH_MS         = 60UL * 1000UL;      // как часто сбрасывать буфер CSV во флеш (и проверять место)
constexpr unsigned long TRIP_SUMMARY_MS       = 5UL * 60UL * 1000UL; // как часто переписывать сводку (защита от обесточивания)
constexpr unsigned long TRIP_END_AFTER_MS     = 2UL * 60UL * 1000UL; // двигатель заглушен / связи нет столько — поездка закончена
constexpr uint32_t      TRIP_MIN_FREE_BYTES   = 32UL * 1024UL;      // меньше свободно — запись останавливается
constexpr uint32_t      TRIP_START_FREE_BYTES = 32UL * 1024UL;      // начать запись можно, если свободно больше минимума на столько
constexpr size_t        TRIP_ROW_MAX          = 160;                // строка CSV не длиннее
