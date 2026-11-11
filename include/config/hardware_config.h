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

// Круглый TFT GC9A01 240x240 (SPI) — только для окружения с DISPLAY_TFT.
// Пины подобраны так, чтобы не пересекаться с LED (8); кнопки TFT-сборки — GPIO3 и GPIO5.
// ПРОВЕРЬТЕ по вашей распиновке/разводке.
constexpr uint16_t TFT_WIDTH   = 240;
constexpr uint16_t TFT_HEIGHT  = 240;
constexpr int8_t   TFT_SCLK    = 4;
constexpr int8_t   TFT_MOSI    = 6;
constexpr int8_t   TFT_CS      = 10;
constexpr int8_t   TFT_DC      = 7;
constexpr int8_t   TFT_RST     = 9;
constexpr int8_t   TFT_BL      = -1;   // подсветка, -1 если подключена к 3V3
constexpr uint32_t TFT_SPI_HZ  = 40000000;
constexpr uint8_t  TFT_ROTATION = 0;

// Кнопки. В TFT-сборке GPIO4/7 заняты SPI (SCLK/DC), поэтому кнопки на других пинах.
#if defined(DISPLAY_TFT)
constexpr uint8_t TOUCH_BUTTON_PIN   = 3;  // GPIO3 — переключение страниц
constexpr uint8_t PROFILE_BUTTON_PIN = 5;  // GPIO5 — меню пресетов
#else
constexpr uint8_t TOUCH_BUTTON_PIN   = 7;  // GPIO7 — переключение страниц
constexpr uint8_t PROFILE_BUTTON_PIN = 4;  // GPIO4 — меню пресетов
#endif

// Индикаторный светодиод (ESP32-C3 SuperMini)
constexpr uint8_t LED_PIN        = 8;
constexpr bool    LED_ACTIVE_LOW = true;
