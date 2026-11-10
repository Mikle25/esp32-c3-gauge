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

// Кнопки
constexpr uint8_t TOUCH_BUTTON_PIN   = 7;  // GPIO7 — переключение страниц
constexpr uint8_t PROFILE_BUTTON_PIN = 4;  // GPIO4 — меню пресетов

// Индикаторный светодиод (ESP32-C3 SuperMini)
constexpr uint8_t LED_PIN        = 8;
constexpr bool    LED_ACTIVE_LOW = true;
