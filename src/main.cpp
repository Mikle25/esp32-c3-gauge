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
static bool          profileBtnDown = false;
static unsigned long profileBtnDownMs = 0;
static bool          profileLongFired = false;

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
  //  GPIO4 — МЕНЮ ПРЕСЕТОВ
  //  Короткий клик  → открыть меню / курсор вниз
  //  Длинное (2с)  → открыть меню / выбрать пресет
  // ============================================================
  {
    bool isDown = (digitalRead(PROFILE_BUTTON_PIN) == LOW);

    if (isDown && !profileBtnDown)
    {
      profileBtnDown = true;
      profileBtnDownMs = currentMillis;
      profileLongFired = false;
    }
    else if (isDown && profileBtnDown && !profileLongFired)
    {
      if (currentMillis - profileBtnDownMs >= PROFILE_LONG_PRESS_MS)
      {
        profileLongFired = true;
        lastUserActivityTime = currentMillis;

        if (menuActive)
        {
          // Длинное в меню — выбрать пресет и выйти
          currentProfile = menuCursor;
          currentPage = 0;
          menuActive = false;
          buttonPressed = false;
          lastDebounceTime = currentMillis;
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
          // Длинное вне меню — открыть меню
          menuActive = true;
          menuCursor = currentProfile;
          buttonPressed = false;
          lastDebounceTime = currentMillis;
          Serial.println("[MENU] open (long press)");
        }
      }
    }
    else if (!isDown && profileBtnDown)
    {
      profileBtnDown = false;

      if (!profileLongFired)
      {
        if (currentMillis - lastProfileDebounceTime > debounceDelay)
        {
          lastProfileDebounceTime = currentMillis;
          lastUserActivityTime = currentMillis;

          if (menuActive)
          {
            // В меню — курсор вниз
            menuCursor = (menuCursor + 1) % totalProfiles;
          }
          else
          {
            // Вне меню — открыть меню
            menuActive = true;
            menuCursor = currentProfile;
            buttonPressed = false;
            lastDebounceTime = currentMillis;
            Serial.println("[MENU] open (short press)");
          }
        }
      }
      profileLongFired = false;
    }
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
      if (doConnect) { setState(STATE_CONNECTING); startBLEConnect(); }
      else           { setState(STATE_WAIT_RESCAN); }
    }
    break;

  case STATE_CONNECTING:
    if (!processConnectAttempts())
    {
      if (getConnectResult()) setState(STATE_INIT);
      else                    setState(STATE_WAIT_RESCAN);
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

    if (currentMillis - lastTesterPresentTime >= TESTER_PRESENT_INTERVAL
        && !isAwaitingPollResponse())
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