#pragma once

// Прежние жёстко заданные UUID vLinker (больше не используются —
// сервис и характеристики определяются динамически при подключении).
// constexpr const char *BLE_ADVERTISE_UUID = "18F0";
// constexpr const char *BLE_SERVICE_UUID   = "E7810A71-73AE-499D-8C15-FAA9AEF0C3F2";
// constexpr const char *BLE_CHAR_UUID      = "BEF8D6C9-9C21-4C9E-B632-BD58C1009F9F";

// Сервисы, по которым в рекламе узнаём типичные BLE-ELM327 адаптеры
constexpr const char *BLE_KNOWN_ADV_UUIDS[] = {"18F0", "FFF0", "FFE0", "AE00"};

// Подстроки имени (без учёта регистра) для поиска адаптера
constexpr const char *BLE_NAME_HINTS[] = {"vlinker", "obd", "elm", "vgate", "icar", "veepeak", "viecar", "carista"};
