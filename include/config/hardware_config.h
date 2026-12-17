#pragma once
#include <stdint.h>

// Аппаратная конфигурация: пины, дисплей, светодиод.
// Меняется при смене платы / распиновки.

// OLED SSD1306
constexpr uint8_t SCREEN_WIDTH   = 128;
constexpr uint8_t SCREEN_HEIGHT  = 64;
constexpr int8_t  OLED_RESET     = -1;
constexpr uint8_t SCREEN_ADDRESS = 0x3C;
constexpr uint8_t I2C_SDA        = 5;
constexpr uint8_t I2C_SCL        = 6;

// Кнопки.
// Страницы: активный уровень HIGH — сейчас сенсорный модуль; микрик на замену ставится
// на тот же GPIO7 между пином и 3V3, прошивку менять не нужно.
// Меню: микрик между пином и GND (внутренняя подтяжка к 3V3).
constexpr uint8_t PAGE_BUTTON_PIN = 7;  // GPIO7 — переключение страниц
constexpr uint8_t MENU_BUTTON_PIN = 4;  // GPIO4 — меню

// Индикаторный светодиод (ESP32-C3 SuperMini)
constexpr uint8_t LED_PIN        = 8;
constexpr bool    LED_ACTIVE_LOW = true;
