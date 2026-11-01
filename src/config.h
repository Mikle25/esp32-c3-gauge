#pragma once
#include <Arduino.h>

// Настройки дисплея OLED
#define SCREEN_WIDTH   128
#define SCREEN_HEIGHT  64
#define OLED_RESET     -1
#define SCREEN_ADDRESS 0x3C
#define I2C_SDA        5
#define I2C_SCL        6

// Периферия (Кнопка и LED)
#define TOUCH_BUTTON_PIN 7
#define LED_PIN          8
#define LED_ACTIVE_LOW   1

// Тайминги
#define LED_BLINK_INTERVAL 250
#define SCAN_TIME_SECONDS  5
#define SLEEP_TIME_SECONDS 0
#define BLE_CONNECT_RETRIES 3
#define BLE_CONNECT_PAUSE_MS 2000
#define RESCAN_DELAY_MS    15000

const unsigned long debounceDelay = 200;

// === ИЗМЕНЕНО: интервал опроса увеличен до 150 мс.
// Реальный ответ vLinker (BLE + UDS) приходит за 100–250 мс,
// опрашивать чаще — только блокировать loop() без пользы. ===
const unsigned long PID_POLL_INTERVAL = 150;

// === ДОБАВЛЕНО: таймаут ожидания ответа на один запрос PID.
// Если vLinker не ответил — сбрасываем флаг занятости и идём дальше,
// чтобы не залипнуть навсегда. ===
const unsigned long PID_RESPONSE_TIMEOUT_MS = 1000;

const unsigned long TESTER_PRESENT_INTERVAL = 4000;
const unsigned long ACTIVE_SLEEP_TIMEOUT_MS = 3600000; // 1 час бездействия → сон

#define BLE_ADVERTISE_UUID "18F0"
#define BLE_SERVICE_UUID   "E7810A71-73AE-499D-8C15-FAA9AEF0C3F2"
#define BLE_CHAR_UUID      "BEF8D6C9-9C21-4C9E-B632-BD58C1009F9F"

// Макросы управления LED
inline void ledOn()  { digitalWrite(LED_PIN, LED_ACTIVE_LOW ? LOW  : HIGH); }
inline void ledOff() { digitalWrite(LED_PIN, LED_ACTIVE_LOW ? HIGH : LOW ); }

inline void updateLedBlink() {
  static unsigned long lastLedToggleTime = 0;
  static bool ledBlinkState = false;
  unsigned long now = millis();
  if (now - lastLedToggleTime >= LED_BLINK_INTERVAL) {
    lastLedToggleTime = now;
    ledBlinkState = !ledBlinkState;
    if (ledBlinkState) ledOn(); else ledOff();
  }
}

// ============================================================
//  ГРАФИКА: БИТМАПЫ ИКОНОК (Размер 8x8 пикселей)
// ============================================================
static const unsigned char icon_search[] PROGMEM = {
  0b11111111, 0b10000001, 0b01000010, 0b00100100,
  0b00100100, 0b01000010, 0b10000001, 0b11111111
};

static const unsigned char icon_check[] PROGMEM = {
  0b00000000, 0b00000001, 0b00000011, 0b00000110,
  0b01001100, 0b01101000, 0b00110000, 0b00010000
};

static const unsigned char icon_sleep[] PROGMEM = {
  0b11111100, 0b00011000, 0b00110000, 0b01111100,
  0b00000000, 0b00111000, 0b00010000, 0b00111000
};