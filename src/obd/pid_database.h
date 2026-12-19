#pragma once
#include "gauge_core/settings.h"
#include "gauge_core/uds.h"
#include "obd/bmw_pid_entry.h"
#include "obd/obd_types.h"

// База параметров OBD.
//  - Описания всех PID (~330 шт.) — константная таблица во флеше (data/b48_pid_data.h), поиск бинарный.
//  - Состояние (значение, счётчики) хранится только у «отслеживаемых» PID — см. trackParam().

// Подготовка: отслеживаются PID всех страниц всех профилей, атмосферное давление и обороты.
// Остальные модули (здоровье, журнал) добавляют свои PID через trackParam() в своём init.
void initObdDatabase();

// Есть ли PID в таблице прошивки или среди правок настроек s
bool pidKnown(uint16_t pid, const gc::Settings &s);

// Состояние PID. Выделяет слот, если PID ещё не отслеживался; nullptr — нет в таблице или слоты кончились.
OBDParameter *trackParam(uint16_t pid);
// Только поиск среди отслеживаемых (nullptr, если PID не отслеживается)
OBDParameter *findParamByPid(uint16_t pid);
uint8_t trackedParamCount();
OBDParameter *trackedParamAt(uint8_t index); // для проверки на столе (fake_car)

inline bool paramHasValue(const OBDParameter &p) { return p.hasValue; }
void paramClear(OBDParameter &p);
uint32_t paramAgeMs(const OBDParameter &p, uint32_t nowMs);
// Записать новое значение (с учётом сглаживания)
void paramApplyValue(OBDParameter &p, float newVal, uint32_t nowMs);

float paramDisplayValue(const OBDParameter &param, bool smoothed = true); // с учётом gauge/атмосферы

// Для gc::parseReadByDid: длина и знаковость берутся из базы
bool pidDidLookup(uint16_t did, gc::DidInfo *out, void *ctx);
