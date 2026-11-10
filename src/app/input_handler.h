#pragma once
#include <stdint.h>

// Обработка кнопок: GPIO7 — страницы, GPIO4 — меню (удержание = выбор).
void initInput();
void handleInput(unsigned long now);

// Сигналы для главного цикла
extern volatile bool pageChanged;
extern unsigned long lastUserActivityTime;
extern unsigned long lastPidPollTime; // сбрасывается после немедленной отправки опроса
