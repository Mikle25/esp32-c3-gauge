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
#define TOUCH_BUTTON_PIN 4
#define LED_PIN          8    
#define LED_ACTIVE_LOW   1    

// Тайминги
#define LED_BLINK_INTERVAL 250   
#define SCAN_TIME_SECONDS  5
#define SLEEP_TIME_SECONDS 0     
#define BLE_CONNECT_RETRIES 3
#define BLE_CONNECT_PAUSE_MS 2000
#define RESCAN_DELAY_MS    15000

const unsigned long debounceDelay = 300;             
const unsigned long PID_POLL_INTERVAL = 40;       // ИСПРАВЛЕНО: Опрашивать шину каждые 40 мс (это ~25 кадров в секунду!)
const unsigned long TESTER_PRESENT_INTERVAL = 4000; // ИСПРАВЛЕНО: Увеличили до 4 сек, чтобы реже перебивать поток оборотов пакетом 3E00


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
// Иконка Bluetooth (активна)
const unsigned char bitmap_ble[] PROGMEM = {
  0x10, 0x18, 0x14, 0x16, 0x16, 0x14, 0x18, 0x10
};

// Иконка Bluetooth (неактивна / перечёркнута)
const unsigned char bitmap_ble_off[] PROGMEM = {
  0x10, 0x18, 0x14, 0x16, 0x16, 0x14, 0x18, 0x10
};

// Иконка песочных часов (CONNECTING / INIT)
const unsigned char bitmap_hourglass[] PROGMEM = {
  0x7E, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x7E
};

// Иконка сна / ожидания (WAIT_RESCAN)
const unsigned char bitmap_sleep[] PROGMEM = {
  0x3C, 0x42, 0x81, 0x81, 0x81, 0x81, 0x42, 0x3C
};
