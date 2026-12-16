#pragma once
#include <Arduino.h>
#include "gauge_core/health_engine.h"

// Монитор здоровья авто: детерминированные правила (health_rules.cpp) над значениями PID.
// Работает при любой открытой странице: нужные PID опрашиваются через список наблюдения.
//
// ВАЖНО: это подсказка, а не замена штатных предупреждений автомобиля. Пороги — стартовые,
// их нужно проверить на вашей машине (см. команду `health` в Serial-консоли).

extern const gc::HealthRule HEALTH_RULES[];
extern const size_t HEALTH_RULE_COUNT;

void healthInit();                    // после pollerInit(): регистрирует PID правил в списке наблюдения
void healthTick(uint32_t nowMs);      // вызывать каждую итерацию loop(); внутри ограничена HEALTH_TICK_MS

const gc::HealthEngine &healthEngine();
gc::Severity healthWorst();
size_t healthActiveAlerts(gc::ActiveAlert *out, size_t max);
void healthResetStats();              // начало поездки

// Баннер «новая тревога»: показывается ALERT_SPLASH_*_MS после повышения уровня
struct HealthBanner
{
    bool show;
    gc::Severity sev;
    const char *title;
    const char *hint;
    float metric;
};
HealthBanner healthBanner(uint32_t nowMs);

// Печать состояния всех правил (Serial-команда `health`)
void healthPrintStatus(Print &out);

// Список для экрана HEALTH: включённые правила по порядку
size_t healthListCount();
size_t healthListRule(size_t i); // индекс правила в HEALTH_RULES
