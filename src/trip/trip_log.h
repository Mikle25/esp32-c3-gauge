#pragma once
#include <Arduino.h>

// Журнал поездок во флеше (LittleFS). Подробности и лимиты — config/trip_config.h.
// Нужен как источник данных для разбора поездок (в том числе внешним ИИ-агентом):
// файлы можно снять через Serial-консоль (`trips`, `dump N`, `sum N`).

void tripInit();                       // монтирует ФС, регистрирует PID журнала в списке наблюдения
void tripTick(uint32_t nowMs);         // вызывать каждую итерацию loop()
void tripEnd(const char *reason);      // завершить поездку (потеря связи, сон), если она идёт
bool tripActive();
uint32_t tripCurrentId();

// Команды Serial-консоли
void tripPrintList(Print &out);
bool tripPrintFile(Print &out, uint32_t id, bool summary);
void tripEraseAll(Print &out);
