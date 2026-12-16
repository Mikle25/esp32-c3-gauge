#pragma once
#include <stdint.h>
#include "config/display_config.h"

// Протокольные константы OBD/UDS
constexpr uint16_t AMBIENT_PID      = 0x4201;  // атмосферное давление
constexpr uint8_t  UDS_SERVICE_READ = 0x22;
// TFT показывает до 6 значений на странице (запрашиваются группами по MAX_PIDS_PER_REQUEST),
// OLED — до 4.
#if defined(DISPLAY_TFT)
constexpr uint8_t  MAX_PIDS_PER_PAGE = 6;
#else
constexpr uint8_t  MAX_PIDS_PER_PAGE = 4;
#endif
constexpr uint8_t  MAX_PIDS_PER_REQUEST = 2;

// Сколько PID одновременно хранят состояние в RAM (страницы + правила здоровья + журнал поездки).
// Таблица B48 содержит ~330 PID, но состояние нужно только тем, что реально опрашивается.
constexpr uint8_t  MAX_TRACKED_PARAMS = 64;

// Сглаживание показаний на дисплее: постоянная времени (мс), не зависит от частоты опроса
constexpr uint16_t SMOOTH_TAU_MS = 800;

// Список наблюдения: на каждые N тактов опроса — максимум один запрос из списка наблюдения
constexpr uint8_t  WATCH_EVERY_N = 3;

// Обороты — признак «двигатель работает» (сон, начало/конец поездки, условия правил)
constexpr uint16_t RPM_PID            = 0x4807;
constexpr float    ENGINE_RUNNING_RPM = 300.0f;  // выше — двигатель работает
constexpr float    ENGINE_OFF_RPM     = 100.0f;  // ниже (при свежих данных) — двигатель точно заглушен
constexpr uint32_t ENGINE_RPM_MAX_AGE_MS = 15000;
constexpr uint32_t ENGINE_RPM_POLL_MS    = 3000;
