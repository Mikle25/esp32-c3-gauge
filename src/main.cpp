#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <WiFi.h>
#include "config.h"
#include "obd_parameters.h"
#include "ble_manager.h"
#include "esp_sleep.h"

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
volatile uint8_t currentPage = 0;
volatile bool pageChanged = false;
volatile unsigned long lastDebounceTime = 0;
unsigned long lastPidPollTime = 0;
unsigned long lastTesterPresentTime = 0;

void IRAM_ATTR handleButtonPress()
{
  unsigned long currentTime = millis();
  if (currentTime - lastDebounceTime > debounceDelay)
  {
    currentPage = (currentPage + 1) % totalPages;
    pageChanged = true;
    lastDebounceTime = currentTime;
  }
}

// ИСПРАВЛЕНО: Реализация функции приведена в идеальное соответствие с .h файлом
void updateDisplay(String status)
{
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);

  // Верхний статус-бар
  display.drawBitmap(0, 0, bitmap_ble, 8, 8, SSD1306_WHITE);
  if (!connected)
    display.drawLine(0, 0, 8, 8, SSD1306_WHITE);
  display.drawBitmap(10, 0, bitmap_wifi, 8, 8, SSD1306_WHITE);
  display.drawLine(10, 0, 18, 8, SSD1306_WHITE);

  display.setCursor(24, 0);
  display.print(status);
  display.setCursor(104, 0);
  display.printf("%d/%d", currentPage + 1, totalPages);
  display.drawLine(0, 9, 128, 9, SSD1306_WHITE);

  DisplayPage activePage = displayPages[currentPage];

  // Динамическая Grid-сетка
  if (activePage.paramCount == 1)
  {
    display.setCursor(0, 13);
    display.print(activePage.params[0]->label);
    display.setCursor(0, 32);
    if (activePage.params[0]->value < -200.0f)
    {
      display.setTextSize(3);
      display.print("---");
    }
    else
    {
      display.setTextSize(3);
      display.print(activePage.params[0]->value, 1);
    }
  }
  else if (activePage.paramCount == 2)
  {
    // Верхняя строка
    display.setTextSize(1);
    display.setCursor(0, 14);
    display.print(activePage.params[0]->label);
    display.setCursor(85, 14);
    if (activePage.params[0]->value < -200.0f)
      display.print("---");
    else
      display.printf("%.1f", activePage.params[0]->value);

    display.drawLine(0, 36, 128, 36, SSD1306_WHITE);

    // Нижняя строка
    display.setCursor(0, 48);
    display.print(activePage.params[1]->label);
    display.setCursor(85, 48);
    if (activePage.params[1]->value < -200.0f)
      display.print("---");
    else
      display.printf("%.1f", activePage.params[1]->value);
  }
  else if (activePage.paramCount >= 3)
  {
    display.drawLine(64, 10, 64, 64, SSD1306_WHITE);
    display.drawLine(0, 37, 128, 37, SSD1306_WHITE);

    // Квадрант 1
    display.setCursor(2, 13);
    display.print(activePage.params[0]->label.substring(0, 6));
    display.setCursor(2, 25);
    if (activePage.params[0]->value < -200.0f)
      display.print("---");
    else
      display.printf("%.0f", activePage.params[0]->value);

    // Квадрант 2
    display.setCursor(68, 13);
    display.print(activePage.params[1]->label.substring(0, 6));
    display.setCursor(68, 25);
    if (activePage.params[1]->value < -200.0f)
      display.print("---");
    else
      display.printf("%.0f", activePage.params[1]->value);

    // Квадрант 3
    display.setCursor(2, 41);
    display.print(activePage.params[2]->label.substring(0, 6));
    display.setCursor(2, 53);
    if (activePage.params[2]->value < -200.0f)
      display.print("---");
    else
      display.printf("%.0f", activePage.params[2]->value);

    // Квадрант 4
    if (activePage.paramCount == 4)
    {
      display.setCursor(68, 41);
      display.print(activePage.params[3]->label.substring(0, 6));
      display.setCursor(68, 53);
      if (activePage.params[3]->value < -200.0f)
        display.print("---");
      else
        display.printf("%.0f", activePage.params[3]->value);
    }
  }
  display.display();
}

void goToSleep()
{
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 20);
  display.print("SLEEP MODE...");
  display.display();
  ledOff();
  delay(2000);
  esp_deep_sleep_start();
}

void setup()
{
  delay(1500);
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  ledOff();
  WiFi.mode(WIFI_OFF);

  Wire.begin(I2C_SDA, I2C_SCL);
  Wire.setClock(400000); // ИСПРАВЛЕНО: Разгон шины дисплея до 400 кГц (Fast Mode)

  if (!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS))
    for (;;)
      ;

  pinMode(TOUCH_BUTTON_PIN, INPUT_PULLDOWN);
  attachInterrupt(digitalPinToInterrupt(TOUCH_BUTTON_PIN), handleButtonPress, RISING);

  // ИСПРАВЛЕНО: Одноаргументный вызов
  updateDisplay("SCANNING...");
  initBLEScanner();

  BLEScan *pBLEScan = BLEDevice::getScan();
  unsigned long startScanTime = millis();

  while (!doConnect)
  {
    if (millis() - startScanTime >= SCAN_TIMEOUT_MS)
      goToSleep();
    pBLEScan->start(SCAN_TIME_SECONDS, false);
    unsigned long scanEnd = millis() + (SCAN_TIME_SECONDS * 1000UL);
    while (millis() < scanEnd && !doConnect)
    {
      updateLedBlink();
      delay(20);
    }
  }
}

void loop()
{
  unsigned long currentMillis = millis();
  if (!connected)
    updateLedBlink();
  else
    ledOn();

  if (doConnect)
  {
    // ИСПРАВЛЕНО: Одноаргументный вызов
    updateDisplay("CONNECTING...");
    bool ok = false;
    for (int attempt = 1; attempt <= BLE_CONNECT_RETRIES && !ok; attempt++)
    {
      ok = startBLEConnect();
      if (!ok)
      {
        unsigned long pauseStart = millis();
        while (millis() - pauseStart < BLE_CONNECT_PAUSE_MS)
        {
          updateLedBlink();
          delay(20);
        }
      }
    }
    if (ok && initVLinkerAdapter())
    {
      // ИСПРАВЛЕНО: Чистый вызов без лишнего текста
      updateDisplay("");
      lastPidPollTime = millis();
      lastTesterPresentTime = millis();
    }
    else
    {
      goToSleep();
    }
    doConnect = false;
  }

  if (connected)
  {
    if (pageChanged)
    {
      pageChanged = false;
      updateDisplay("");
      sendCommandAndWait(buildCurrentPageMultiPid());
      lastPidPollTime = currentMillis;
    }
    if (currentMillis - lastTesterPresentTime >= TESTER_PRESENT_INTERVAL)
    {
      lastTesterPresentTime = currentMillis;
      sendCommandAndWait("3E00");
    }
    if (currentMillis - lastPidPollTime >= PID_POLL_INTERVAL)
    {
      lastPidPollTime = currentMillis;
      String dynamicMultiPid = buildCurrentPageMultiPid();
      sendCommandAndWait(dynamicMultiPid);
    }
  }
}
