#pragma once
#include <Arduino.h>
#include "gauge_core/data_type.h"

// Состояние одного опрашиваемого PID.
// Константные данные (описание, формула) лежат во флеше в data/b48_pid_data.h; здесь — копия того,
// что нужно на горячем пути, плюс текущее значение. Объекты создаются только для PID, которые
// реально используются (страницы, правила здоровья, журнал поездки) — см. pid_database.cpp.
struct OBDParameter
{
    uint16_t pid;
    const char *label;
    const char *units;
    gc::DataType dataType;
    uint8_t decimals;
    bool gauge;          // заполняется из data/gauge_pids.h: показывать избыточное давление
    float multiply;
    float divide;
    float add;
    uint16_t smoothTauMs; // 0 — без сглаживания

    // значение
    bool hasValue;        // false — данных ещё нет (на экране "---")
    float value;          // после сглаживания
    float raw;            // как пришло от машины (для журнала)
    uint32_t lastUpdateMs;

    // диагностика
    uint32_t okCount;     // сколько раз значение получено
    uint32_t missCount;   // сколько раз PID не пришёл в ответе
    uint32_t lastReqMs;   // когда последний раз запрашивали
};
