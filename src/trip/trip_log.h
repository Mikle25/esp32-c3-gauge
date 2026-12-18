#pragma once
#include <Arduino.h>

// Журнал записи (RECORD) во флеше (LittleFS). Подробности и лимиты — config/trip_config.h.
// Что писать и как часто — в настройках (log), запись включается пунктом меню RECORD.
// Файлы можно снять через Serial-консоль (`trips`, `dump N`, `sum N`).

void tripInit();                       // монтирует ФС
void tripTick(uint32_t nowMs);         // вызывать каждую итерацию loop()
const char *tripStart(uint32_t nowMs); // начать запись: nullptr — началась, иначе причина отказа для экрана
void tripEnd(const char *reason);      // завершить запись (стоп, потеря связи, сон), если она идёт
bool tripActive();
uint32_t tripCurrentId();
uint32_t tripElapsedS();               // сколько идёт запись
bool tripStorageFull();                // последняя запись остановилась из-за нехватки места

// Команды Serial-консоли
void tripPrintList(Print &out);
bool tripPrintFile(Print &out, uint32_t id, bool summary);
void tripEraseAll(Print &out);
