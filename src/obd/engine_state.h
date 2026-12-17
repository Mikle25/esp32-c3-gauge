#pragma once
#include <Arduino.h>

// Состояние двигателя по оборотам (PID RPM_PID опрашивается через список наблюдения).
enum EngineState : uint8_t
{
    ENGINE_UNKNOWN, // нет свежих данных об оборотах (нет связи или PID не отвечает)
    ENGINE_OFF,     // свежие данные: обороты ниже ENGINE_OFF_RPM
    ENGINE_RUNNING  // свежие данные: обороты выше ENGINE_RUNNING_RPM
};

void engineStateInit();                 // регистрирует RPM в списке наблюдения
EngineState engineState(uint32_t nowMs);

// Сколько мс подряд двигатель определяется как заглушенный (0 — не заглушен/неизвестно).
// Отсчёт ведёт engineState(), поэтому её нужно вызывать регулярно (главный цикл делает это).
uint32_t engineOffForMs(uint32_t nowMs);
