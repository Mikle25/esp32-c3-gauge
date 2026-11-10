#pragma once
#include <Arduino.h>

// Неблокирующий опрос PID, разбор ответов, кэш атмосферного давления.

void resetPollQueue();
bool sendNextPollGroup();
void clearPageValues(uint8_t pageIdx);
bool isAwaitingPollResponse();
void onPollResponseReceived(); // вызывается BLE-слоем по завершении ответа

void pausePidPolling();
void resumePidPolling();

// Отправить сырой запрос (без '\r') и занять канал до ответа/таймаута
void sendObdRequest(const String &req);

// Разбор строки ответа адаптера (62.. — PID, 59.. — DTC)
void parseVLinkerResponse(const String &line);

// Атмосферное давление (опрос раз в 10 минут). Вызывать из loop() в STATE_ACTIVE.
void pollAmbientIfDue();
