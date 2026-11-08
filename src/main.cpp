#include <Arduino.h>
#include <WiFi.h>
#include "config.h"
#include "obd_parameters.h"
#include "ble_manager.h"
#include "display_manager.h"
#include "esp_sleep.h"
#include <driver/gpio.h>

volatile uint8_t currentPage = 0;
volatile bool pageChanged = false;
volatile bool buttonPressed = false;
unsigned long lastDebounceTime = 0;
unsigned long lastPidPollTime = 0;
unsigned long lastTesterPresentTime = 0;
unsigned long lastUserActivityTime = 0;

// Состояние второй кнопки (GPIO4)
static unsigned long lastProfileDebounceTime = 0;
static bool profileBtnDown = false;
static unsigned long profileBtnDownMs = 0;
static bool profileLongFired = false;

DeviceState deviceState = STATE_SCANNING;
unsigned long stateEnterTime = 0;

void IRAM_ATTR handleButtonPress() { buttonPressed = true; }

void goToSleep()
{
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 20);
  display.print("SLEEP MODE...");
  display.display();
  ledOff();
  delay(2000);

  gpio_wakeup_enable((gpio_num_t)TOUCH_BUTTON_PIN, GPIO_INTR_HIGH_LEVEL);
  esp_sleep_enable_gpio_wakeup();
  esp_light_sleep_start();
  esp_restart();
}

static bool initDone = false;

void setState(DeviceState newState)
{
  deviceState = newState;
  stateEnterTime = millis();
  if (newState == STATE_CONNECTING)
    initDone = false;
}

void setup()
{
  delay(1500);
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  ledOff();
  WiFi.mode(WIFI_OFF);

  initObdDatabase();
  initDisplay();
  showBootLogo();

  pinMode(TOUCH_BUTTON_PIN, INPUT_PULLDOWN);
  attachInterrupt(digitalPinToInterrupt(TOUCH_BUTTON_PIN), handleButtonPress, RISING);

  pinMode(PROFILE_BUTTON_PIN, INPUT_PULLUP);

  lastUserActivityTime = millis();
  updateDisplay();

  initBLEScanner();
  restartScan();
  setState(STATE_SCANNING);
}

static unsigned long lastDisplayUpdate = 0;
static const unsigned long DISPLAY_FRAME_MS = 33;

void loop()
{
  unsigned long currentMillis = millis();

  ledOff();

  // ============================================================
  //  GPIO7 — ПЕРЕКЛЮЧЕНИЕ СТРАНИЦ
  //  При открытом меню кнопка ПОЛНОСТЬЮ игнорируется.
  // ============================================================
  if (buttonPressed)
  {
    buttonPressed = false;

    if (menuActive)
    {
      // Меню открыто — GPIO7 игнорируем полностью.
    }
    else if (currentMillis - lastDebounceTime > debounceDelay)
    {
      lastDebounceTime = currentMillis;
      lastUserActivityTime = currentMillis;

      uint8_t pc = profiles[currentProfile].pageCount;
      currentPage = (currentPage + 1) % pc;
      pageChanged = true;
    }
  }

  // ============================================================
  //  GPIO4 — МЕНЮ (вход/выбор — удержание 1 сек)
  //  Вне меню:  короткий клик  = ничего
  //             удержание 1с   = открыть меню
  //  В меню:    короткий клик  = курсор вниз
  //             удержание 1с   = выбрать текущий пункт
  // ============================================================
  {
    bool isDown = (digitalRead(PROFILE_BUTTON_PIN) == LOW); // микрик на GND

    if (isDown && !profileBtnDown)
    {
      profileBtnDown = true;
      profileBtnDownMs = currentMillis;
      profileLongFired = false;
    }
    else if (isDown && profileBtnDown && !profileLongFired)
    {
      // Удержание ≥ 1 сек
      if (currentMillis - profileBtnDownMs >= PROFILE_LONG_PRESS_MS)
      {
        profileLongFired = true;
        lastUserActivityTime = currentMillis;

        if (menuActive)
        {
          // --- УДЕРЖАНИЕ В МЕНЮ = ВЫБОР ---
          if (menuScreen == MENU_MAIN)
          {
            if (menuCursor == 0)
            {
              menuScreen = MENU_PROFILES;
              menuCursor = 0;
            }
            else if (menuCursor == 1)
            {
              menuScreen = MENU_ERRORS;
              menuCursor = 0;
            }
            else
            {
              menuActive = false;
            } // EXIT
          }
          else if (menuScreen == MENU_PROFILES)
          {
            if (menuCursor < totalProfiles)
            {
              // Выбран профиль
              currentProfile = menuCursor;
              currentPage = 0;
              menuActive = false;
              pageChanged = true;
              if (deviceState == STATE_ACTIVE)
              {
                clearPageValues(currentPage);
                resetPollQueue();
                sendNextPollGroup();
                lastPidPollTime = currentMillis;
              }
              Serial.printf("[PROFILE] -> %s\n", profiles[currentProfile].name);
            }
            else
            {
              // BACK → главное меню
              menuScreen = MENU_MAIN;
              menuCursor = 0;
            }
          }
          else if (menuScreen == MENU_ERRORS)
          {
            if (menuCursor == 0)
            {
              // SCAN
              requestDTCs();
            }
            else
            {
              // BACK → главное меню
              menuScreen = MENU_MAIN;
              menuCursor = 0;
            }
          }
          else if (menuScreen == MENU_ERROR_RESULT)
          {
            // BACK → экран ошибок
            menuScreen = MENU_ERRORS;
            menuCursor = 0;
            errorListCursor = 0;
          }
        }
        else
        {
          // --- УДЕРЖАНИЕ ВНЕ МЕНЮ = ОТКРЫТЬ МЕНЮ ---
          menuActive = true;
          menuScreen = MENU_MAIN;
          menuCursor = 0;
          buttonPressed = false;
          lastDebounceTime = currentMillis;
          Serial.println("[MENU] open");
        }
      }
    }
    else if (!isDown && profileBtnDown)
    {
      profileBtnDown = false;

      if (!profileLongFired)
      {
        // --- КОРОТКИЙ КЛИК ---
        if (currentMillis - lastProfileDebounceTime > debounceDelay)
        {
          lastProfileDebounceTime = currentMillis;
          lastUserActivityTime = currentMillis;

          if (menuActive)
          {
            // В меню: курсор вниз
            if (menuScreen == MENU_MAIN)
              menuCursor = (menuCursor + 1) % MAIN_MENU_COUNT;
            else if (menuScreen == MENU_PROFILES)
              menuCursor = (menuCursor + 1) % (totalProfiles + 1); // +1 BACK
            else if (menuScreen == MENU_ERRORS)
              menuCursor = (menuCursor + 1) % 2;
            else if (menuScreen == MENU_ERROR_RESULT)
            {
              if (dtcCount > 0)
                errorListCursor = (errorListCursor + 1) % dtcCount;
            }
          }
          // Вне меню — короткий клик НИЧЕГО не делает
        }
      }
      profileLongFired = false;
    }
  }
  // ============================================================

  // === ДОБАВЛЕНО: если DTC-скан завершился — показать результат ===
  if (menuActive && menuScreen == MENU_ERRORS && dtcScanDone && !dtcScanActive)
  {
    menuScreen = MENU_ERROR_RESULT;
    errorListCursor = 0;
  }

  if (currentMillis - lastDisplayUpdate >= DISPLAY_FRAME_MS)
  {
    lastDisplayUpdate = currentMillis;
    updateDisplay();
  }

  if (pageChanged)
  {
    pageChanged = false;
    Serial.printf("\n[PAGE] -> %d ('%s') profile='%s'\n",
                  currentPage, getCurrentPage().label.c_str(),
                  profiles[currentProfile].name);

    if (deviceState == STATE_ACTIVE)
    {
      resetPollQueue();
      sendNextPollGroup();
      lastPidPollTime = currentMillis;
    }
  }

  switch (deviceState)
  {
  case STATE_SCANNING:
    if (isScanComplete())
    {
      if (doConnect)
      {
        setState(STATE_CONNECTING);
        startBLEConnect();
      }
      else
      {
        setState(STATE_WAIT_RESCAN);
      }
    }
    break;

  case STATE_CONNECTING:
    if (!processConnectAttempts())
    {
      if (getConnectResult())
        setState(STATE_INIT);
      else
        setState(STATE_WAIT_RESCAN);
    }
    break;

  case STATE_INIT:
    if (!initDone)
    {
      initDone = true;
      if (initVLinkerAdapter())
      {
        setState(STATE_ACTIVE);
        clearPageValues(currentPage);
        resetPollQueue();
        lastPidPollTime = millis();
        lastTesterPresentTime = millis();
      }
      else
      {
        connected = false;
        setState(STATE_WAIT_RESCAN);
      }
    }
    break;

  case STATE_ACTIVE:
    if (!connected)
    {
      restartScan();
      setState(STATE_SCANNING);
      break;
    }

    if (currentMillis - lastUserActivityTime >= ACTIVE_SLEEP_TIMEOUT_MS)
    {
      goToSleep();
      break;
    }

    if (dtcScanActive && (currentMillis - dtcScanStartMs > 2000))
    {
      dtcScanActive = false;
      dtcScanDone = true; // показать "нет ответа"
      Serial.println("[DTC] timeout");
    }

    if (currentMillis - lastTesterPresentTime >= TESTER_PRESENT_INTERVAL && !isAwaitingPollResponse())
    {
      lastTesterPresentTime = currentMillis;
      sendCommandAndWait("3E00");
    }

    if (currentMillis - lastPidPollTime >= PID_POLL_INTERVAL)
    {
      lastPidPollTime = currentMillis;
      sendNextPollGroup();
    }
    break;

  case STATE_WAIT_RESCAN:
    if (currentMillis - stateEnterTime >= RESCAN_DELAY_MS)
    {
      restartScan();
      setState(STATE_SCANNING);
    }
    break;
  }
}