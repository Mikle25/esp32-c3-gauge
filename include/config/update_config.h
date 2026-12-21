#pragma once
#include <stddef.h>
#include <stdint.h>
#include <WiFi.h>

// Обновление по воздуху: откуда брать релизы и лимиты.
// Админка, откуда SYNC берёт настройки. Ключ устройства вводится по USB (команда devkey).
constexpr const char *ADMIN_URL = "https://esp32-c3-gauge-admin.vercel.app";
constexpr const char *RELEASES_URL = "https://github.com/Mikle25/esp32-c3-gauge/releases";

constexpr uint8_t       UPDATE_MAX_VERSIONS  = 8;      // сколько версий показывать в списке
constexpr size_t        UPDATE_MANIFEST_MAX  = 512;    // байт
constexpr unsigned long UPDATE_WIFI_WAIT_MS  = 20000;  // ожидание подключения к выбранной сети
constexpr uint8_t       UPDATE_MAX_NETWORKS  = 8;      // сколько сетей показывать после скана
constexpr wifi_power_t  UPDATE_WIFI_TX_POWER = WIFI_POWER_19_5dBm;
constexpr unsigned long SYNC_RESULT_MS       = 3000;   // сколько показывать итог SYNC
constexpr unsigned long LOG_UPLOAD_TIMEOUT_MS = 40000;  // сервер дольше всего ждёт ответа таблицы
constexpr size_t        LOG_UPLOAD_MAX_FILES = 16;     // за один раз; остальное уйдёт при следующей отправке
constexpr size_t        DTC_MAX_BYTES        = 100000; // словарь ошибок, как в админке
constexpr const char   *DTC_TEMP_FILE        = "/dtc.tmp";
constexpr size_t        SETTINGS_MAX_BYTES   = 16384;  // как в админке
constexpr unsigned long UPDATE_IDLE_MS       = 2UL * 60UL * 1000UL; // никто не нажимает — выходим
