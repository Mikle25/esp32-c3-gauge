#pragma once
#include <stdint.h>

// Протокольные константы OBD/UDS
constexpr uint16_t AMBIENT_PID      = 0x4201;  // атмосферное давление
constexpr uint8_t  UDS_SERVICE_READ = 0x22;
constexpr uint8_t  MAX_PIDS_PER_PAGE = 4;
constexpr uint8_t  MAX_PIDS_PER_REQUEST = 2;
constexpr float    PARAM_VALUE_UNSET = -999.0f;
