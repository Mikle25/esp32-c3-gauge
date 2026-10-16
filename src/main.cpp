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
}

void setup()
{
  delay(1500);
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  ledOff();
  WiFi.mode(WIFI_OFF);

  initDisplay();

  pinMode(TOUCH_BUTTON_PIN, INPUT_PULLDOWN);
  attachInterrupt(digitalPinToInterrupt(TOUCH_BUTTON_PIN), handleButtonPress, RISING);

  updateDisplay();
  initBLEScanner();
  restartScan(); // запускаем первый цикл сканирования
  setState(STATE_SCANNING);
}

void loop()
{
  unsigned long currentMillis = millis();

  // === ОБЩИЕ ДЕЙСТВИЯ ДЛЯ ВСЕХ СОСТОЯНИЙ ===
  // LED: мигает пока не подключены, горит постоянно когда connected
  if (!connected)
    updateLedBlink();
  else
    ledOn();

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

  // Обработка переключения страниц (работает всегда, кроме STATE_INIT)
  if (pageChanged && deviceState != STATE_INIT)
  {
    pageChanged = false;
    if (deviceState == STATE_ACTIVE)
    {
      updateDisplay();
      sendCommandAndWait(buildCurrentPageMultiPid());
      lastPidPollTime = currentMillis;
    }
    else
    {
      updateDisplay();
    }
  }

  // ============================================================
  //  КОНЕЧНЫЙ АВТОМАТ: неблокирующая обработка состояний
  // ============================================================
  switch (deviceState)
  {
    // ----------------------------------------------------------
    case STATE_SCANNING:
    {
      updateDisplay();

      if (doConnect)
      {
        // Устройство найдено колбэком — переходим к подключению
        setState(STATE_CONNECTING);
        startBLEConnect();
        updateDisplay();
        break;
      }

      if (isScanComplete())
      {
        // Скан завершился, устройство не найдено — пауза 15 сек
        setState(STATE_WAIT_RESCAN);
        updateDisplay();
        break;
      }
      break;
    }

    // ----------------------------------------------------------
    case STATE_CONNECTING:
    {
      updateDisplay();

      // processConnectAttempts() делает одну попытку за вызов,
      // возвращает true пока процесс идёт, false когда завершён
      if (!processConnectAttempts())
      {
        // Процесс подключения завершён
        if (getConnectResult())
        {
          // Успех — переходим к инициализации адаптера
          setState(STATE_INIT);
          updateDisplay();
        }
        else
        {
          // Все попытки провалились — пауза 15 сек
          setState(STATE_WAIT_RESCAN);
          updateDisplay();
        }
      }
      break;
    }

    // ----------------------------------------------------------
    case STATE_INIT:
    {
      updateDisplay();

      if (initVLinkerAdapter())
      {
        // Инициализация успешна — переходим в активный режим
        setState(STATE_ACTIVE);
        updateDisplay();
        lastPidPollTime = millis();
        lastTesterPresentTime = millis();
      }
      else
      {
        // Инициализация провалилась — пауза 15 сек
        connected = false;
        setState(STATE_WAIT_RESCAN);
        updateDisplay();
      }
      break;
    }

    // ----------------------------------------------------------
    case STATE_ACTIVE:
    {
      // Обновление дисплея при смене страницы уже обработано выше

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

    // ----------------------------------------------------------
    case STATE_WAIT_RESCAN:
    {
      updateDisplay();

      if (currentMillis - stateEnterTime >= RESCAN_DELAY_MS)
      {
        // Пауза истекла — запускаем новый цикл сканирования
        restartScan();
        setState(STATE_SCANNING);
        updateDisplay();
      }
      break;
    }
  }
}