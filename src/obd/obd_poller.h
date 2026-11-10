#pragma once
#include <Arduino.h>

// Неблокирующий опрос PID, разбор ответов, кэш атмосферного давления.

void resetPollQueue();
bool sendNextPollGroup();
void clearPageValues(uint8_t pageIdx);
bool isAwaitingPollResponse();
// Обработчик строки ответа адаптера: регистрируется в BLE-транспорте (bleSetLineHandler)
void onAdapterLine(const String &line);

// Диагностика: счётчики запросов/ответов и периодический вывод в лог
struct ObdStats
{
    uint32_t requests, responses, timeouts, negative, unparsed;
    uint32_t latencySumMs, latencyMaxMs;
};
void logPollStats();

// Контроль связи: много таймаутов подряд = адаптер молчит
bool obdLinkLost();
void resetLinkMonitor();

void pausePidPolling();
void resumePidPolling();

// Отправить сырой запрос (без '\r') и занять канал до ответа/таймаута
void sendObdRequest(const String &req);

// Разбор строки ответа адаптера (62.. — PID, 59.. — DTC)
void parseVLinkerResponse(const String &line);

// Атмосферное давление (опрос раз в 10 минут). Вызывать из loop() в STATE_ACTIVE.
void pollAmbientIfDue();
