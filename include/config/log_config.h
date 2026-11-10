#pragma once

// Уровень логирования (можно переопределить в platformio.ini: -D LOG_LEVEL=3)
//   1 = ERROR, 2 = WARN, 3 = INFO, 4 = DEBUG, 5 = TRACE
//   INFO  — TX/RX адаптера, события, статистика
//   DEBUG — + декодирование каждого PID (значения raw/итог)
//   TRACE — + сырые BLE-чанки
#ifndef LOG_LEVEL
#define LOG_LEVEL 4
#endif

// Период вывода статистики опроса (мс), 0 = выключить
constexpr unsigned long STATS_INTERVAL_MS = 5000;
