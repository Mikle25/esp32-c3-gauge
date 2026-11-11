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
constexpr float    PARAM_VALUE_UNSET = -999.0f;
