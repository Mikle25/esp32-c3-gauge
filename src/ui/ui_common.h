#pragma once
#include <Arduino.h>
#include "obd/obd_types.h"

// Общие для всех дисплеев функции представления данных.

// Значение параметра строкой ("---" если данных нет; для gauge-PID — с вычтенной атмосферой)
void formatValue(char *buf, size_t sz, const OBDParameter *param);

// Состояние связи для индикатора
enum LinkStatus { LINK_SEARCHING, LINK_CONNECTED, LINK_WAITING };
LinkStatus getLinkStatus();

// true в "включённой" фазе мигания курсора
bool blinkPhaseOn();

// Код DTC для показа (4 hex, старшие 2 байта) и статус: 'C' confirmed, 'P' pending, ' '
uint16_t dtcShortCode(uint8_t idx);
char dtcStatusChar(uint8_t idx);

// ---- тревоги монитора здоровья (общая логика для обоих дисплеев) ----
struct AlertView
{
    bool banner;     // показывать баннер с названием (первые секунды после новой тревоги)
    bool critical;
    bool glyph;      // показывать значок "!" (есть активная тревога, баннер уже скрыт)
    char text[20];   // название тревоги для баннера
};
AlertView getAlertView();

// Строка списка HEALTH: idx < healthListCount() — правило, иначе "BACK"
void healthItemText(uint8_t idx, char *buf, size_t sz);
