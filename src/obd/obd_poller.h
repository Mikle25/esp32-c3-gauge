#pragma once
#include <Arduino.h>

// Неблокирующий опрос PID.
//
// Весь обмен с ЭБУ в состоянии ACTIVE идёт через этот модуль: в каждый момент в полёте максимум
// один запрос. Ответ разбирается по собственным DID (а не по тому, что запрашивали последним),
// поэтому запоздавший ответ не портит данные и не сбрасывает ожидание следующего запроса.

enum RequestKind : uint8_t
{
    REQ_NONE,
    REQ_POLL,    // страница
    REQ_WATCH,   // список наблюдения (монитор здоровья, журнал поездки)
    REQ_TESTER,  // TesterPresent
    REQ_DTC      // чтение ошибок
};

void pollerInit();                                       // один раз в setup()
bool pollerAddWatch(uint16_t pid, uint32_t periodMs);    // PID в список наблюдения (до пользователя страниц не зависит)
// Запись журнала: PID опрашиваются с периодом periodMs; n == 0 — запись окончена
void pollerSetRecording(const uint16_t *pids, uint8_t n, uint32_t periodMs);
void pollerOnConnected(uint32_t nowMs);                  // вход в STATE_ACTIVE
void pollerPageChanged();                                // сменилась страница/профиль: опрос с начала, немедленно
void pollerTick(uint32_t nowMs);                         // вызывать каждую итерацию loop() в STATE_ACTIVE

// Обработчик строки ответа адаптера: регистрируется в BLE-транспорте (bleSetLineHandler)
void onAdapterLine(const char *line);

bool isAwaitingPollResponse();
// Отправить произвольный запрос и занять канал до ответа/таймаута. false — канал занят или нет связи.
bool obdSendRequest(RequestKind kind, const char *req, uint32_t timeoutMs);

// Контроль связи: много таймаутов подряд = адаптер молчит
bool obdLinkLost();
void resetLinkMonitor();

void pausePidPolling();
void resumePidPolling();

void clearPageValues(uint8_t pageIdx);

// Диагностика: счётчики запросов/ответов и периодический вывод в лог
struct ObdStats
{
    uint32_t requests, responses, timeouts, negative, unparsed, late;
    uint32_t latencySumMs, latencyMaxMs;
};
const ObdStats &obdStats();
void logPollStats();
void obdPrintStats(Print &out); // то же в произвольный поток (Serial-консоль), независимо от LOG_LEVEL
