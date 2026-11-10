#include <Arduino.h>
#include <WiFi.h>
#include "app/device_state.h"
#include "app/input_handler.h"
#include "app/power.h"
#include "ble/ble_manager.h"
#include "config/hardware_config.h"
#include "config/timing_config.h"
#include "data/profiles.h"
#include "hal/led.h"
#include "obd/dtc.h"
#include "obd/obd_poller.h"
#include "obd/pid_database.h"
#include "ui/display_manager.h"

DeviceState deviceState = STATE_SCANNING;
static unsigned long stateEnterTime = 0;
static unsigned long lastTesterPresentTime = 0;
static unsigned long lastDisplayUpdate = 0;
static bool initDone = false;

static void setState(DeviceState newState)
{
  deviceState = newState;
  stateEnterTime = millis();
  if (newState == STATE_CONNECTING)
    initDone = false;
}

static void restartPolling(unsigned long now)
{
  resetPollQueue();
  sendNextPollGroup();
  lastPidPollTime = now;
}

static void runStateMachine(unsigned long now)
{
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
        setState(STATE_WAIT_RESCAN);
    }
    break;

  case STATE_CONNECTING:
    if (!processConnectAttempts())
      setState(getConnectResult() ? STATE_INIT : STATE_WAIT_RESCAN);
    break;

  case STATE_INIT:
    if (initDone)
      break;
    initDone = true;
    if (initVLinkerAdapter())
    {
      setState(STATE_ACTIVE);
      clearPageValues(currentPage);
      resetPollQueue();
      lastPidPollTime = lastTesterPresentTime = millis();
    }
    else
    {
      connected = false;
      setState(STATE_WAIT_RESCAN);
    }
    break;

  case STATE_ACTIVE:
    if (!connected)
    {
      restartScan();
      setState(STATE_SCANNING);
      break;
    }

    if (now - lastUserActivityTime >= ACTIVE_SLEEP_TIMEOUT_MS)
    {
      goToSleep();
      break;
    }

    checkDtcTimeout();

    if (now - lastTesterPresentTime >= TESTER_PRESENT_INTERVAL && !isAwaitingPollResponse())
    {
      lastTesterPresentTime = now;
      sendCommandAndWait("3E00");
    }

    pollAmbientIfDue();

    if (now - lastPidPollTime >= PID_POLL_INTERVAL)
    {
      lastPidPollTime = now;
      sendNextPollGroup();
    }
    break;

  case STATE_WAIT_RESCAN:
    if (now - stateEnterTime >= RESCAN_DELAY_MS)
    {
      restartScan();
      setState(STATE_SCANNING);
    }
    break;
  }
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
  initInput();
  updateDisplay();

  initBLEScanner();
  restartScan();
  setState(STATE_SCANNING);
}

void loop()
{
  unsigned long now = millis();
  ledOff();

  handleInput(now);

  // DTC-скан завершился — показать результат
  if (menuActive && menuScreen == MENU_ERRORS && dtcScanDone && !dtcScanActive)
  {
    menuScreen = MENU_ERROR_RESULT;
    errorListCursor = 0;
  }

  if (now - lastDisplayUpdate >= DISPLAY_FRAME_MS)
  {
    lastDisplayUpdate = now;
    updateDisplay();
  }

  if (pageChanged)
  {
    pageChanged = false;
    Serial.printf("\n[PAGE] -> %d ('%s') profile='%s'\n", currentPage,
                  getCurrentPage().label.c_str(), profiles[currentProfile].name);
    if (deviceState == STATE_ACTIVE)
      restartPolling(now);
  }

  runStateMachine(now);
}
