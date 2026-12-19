#pragma once
#include <stdint.h>

// Обработка кнопок: GPIO7 — страницы, GPIO4 — меню (удержание = выбор).
enum ButtonEvent { BUTTON_NONE, BUTTON_PAGE, BUTTON_MENU_SHORT, BUTTON_MENU_LONG, BUTTON_PAGE_LONG };
ButtonEvent pollButtons(unsigned long now); // антидребезг + длинное нажатие
void clearPendingButtons(); // забыть нажатия, накопленные во время блокирующей операции
void initInput();
void handleInput(unsigned long now);

// Сигналы для главного цикла
extern volatile bool pageChanged;
extern unsigned long lastUserActivityTime;
