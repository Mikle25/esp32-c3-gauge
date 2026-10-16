#include <Arduino.h>
#include <WiFi.h>
#include "config.h"
#include "obd_parameters.h"
#include "ble_manager.h"
#include "display_manager.h"
#include "esp_sleep.h"

volatile uint8_t currentPage = 0;
volatile bool pageChanged = false;
volatile bool buttonPressed = false;
unsigned long lastDebounceTime = 0;
unsigned long lastPidPollTime = 0;
unsigned long lastTesterPresentTime = 0;

// Конечный автомат устройства
DeviceState deviceState = STATE_SCANNING;
unsigned long stateEnterTime = 0;  // время входа в текущее состояние (для таймаутов)

// ISR: только выставляет флаг, без millis() и debounce
void IRAM_ATTR handleButtonPress()
{
  buttonPressed = true;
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

// Переход в новое состояние конечного автомата
void setState(DeviceState newState)
{
  deviceState = newState;
  stateEnterTime = millis();
  updateDisplay(); // перерисовка при смене состояния
}

void setup()
{
  delay(1500);
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  ledOff();
  WiFi.mode(WIFI_OFF);

  initDisplay();
  showBootLogo();

  pinMode(TOUCH_BUTTON_PIN, INPUT_PULLDOWN);
  attachInterrupt(digitalPinToInterrupt(TOUCH_BUTTON_PIN), handleButtonPress, RISING);

  updateDisplay();
  initBLEScanner();
  restartScan();
  setState(STATE_SCANNING);
}

void loop()
{
  unsigned long currentMillis = millis();

  // === ОБЩИЕ ДЕЙСТВИЯ ДЛЯ ВСЕХ СОСТОЯНИЙ ===
  // LED: горит только когда connected
  if (connected)
    ledOn();
  else
    ledOff();

  // Debounce кнопки (вынесен из ISR, т.к. millis() не работает в ISR на ESP32)
  if (buttonPressed)
  {
    buttonPressed = false;
    if (currentMillis - lastDebounceTime > debounceDelay)
    {
      currentPage = (currentPage + 1) % totalPages;
      pageChanged = true;
      lastDebounceTime = currentMillis;
    }
  }

  // Обработка переключения страниц (работает всегда)
  if (pageChanged)
  {
    pageChanged = false;
    updateDisplay();
    if (deviceState == STATE_ACTIVE)
    {
      sendCommandAndWait(buildCurrentPageMultiPid());
      lastPidPollTime = currentMillis;
    }
  }

  // ============================================================
  //  КОНЕЧНЫЙ АВТОМАТ: неблокирующая обработка состояний
  // ============================================================
  switch (deviceState)
  {
    case STATE_SCANNING:
    {
      if (doConnect)
      {
        setState(STATE_CONNECTING);
        startBLEConnect();
        break;
      }

      if (isScanComplete())
      {
        setState(STATE_WAIT_RESCAN);
        break;
      }
      break;
    }

    case STATE_CONNECTING:
    {
      if (!processConnectAttempts())
      {
        if (getConnectResult())
          setState(STATE_INIT);
        else
          setState(STATE_WAIT_RESCAN);
      }
      break;
    }

    case STATE_INIT:
    {
      if (initVLinkerAdapter())
      {
        setState(STATE_ACTIVE);
        lastPidPollTime = millis();
        lastTesterPresentTime = millis();
      }
      else
      {
        connected = false;
        setState(STATE_WAIT_RESCAN);
      }
      break;
    }

    case STATE_ACTIVE:
    {
      // Tester Present — поддержание сессии
      if (currentMillis - lastTesterPresentTime >= TESTER_PRESENT_INTERVAL)
      {
        lastTesterPresentTime = currentMillis;
        sendCommandAndWait("3E00");
      }

      // Опрос PID
      if (currentMillis - lastPidPollTime >= PID_POLL_INTERVAL)
      {
        lastPidPollTime = currentMillis;
        String dynamicMultiPid = buildCurrentPageMultiPid();
        sendCommandAndWait(dynamicMultiPid);
      }
      break;
    }

    case STATE_WAIT_RESCAN:
    {
      if (currentMillis - stateEnterTime >= RESCAN_DELAY_MS)
      {
        restartScan();
        setState(STATE_SCANNING);
      }
      break;
    }
  }
}