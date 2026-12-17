#pragma once
#include <stddef.h>
#include <stdint.h>

// Обновление по воздуху: откуда брать релизы и лимиты.
constexpr const char *RELEASES_URL = "https://github.com/Mikle25/esp32-c3-gauge/releases";

constexpr uint8_t       UPDATE_MAX_VERSIONS  = 8;      // сколько версий показывать в списке
constexpr size_t        UPDATE_MANIFEST_MAX  = 512;    // байт
constexpr unsigned long UPDATE_WIFI_WAIT_MS  = 45000;  // точка доступа iPhone появляется не сразу
constexpr unsigned long UPDATE_IDLE_MS       = 2UL * 60UL * 1000UL; // никто не нажимает — выходим
