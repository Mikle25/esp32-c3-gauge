#include "hal/log.h"
#include <Arduino.h>
#include <WiFi.h>
#include "app/device_state.h"
#include "app/input_handler.h"
#include "app/power.h"
#include "ble/ble_transport.h"
#include "ble/vlinker_adapter.h"
#include "config/hardware_config.h"
#include "config/timing_config.h"
#include "data/profiles.h"
#include "hal/led.h"
#include "config/log_config.h"
#include "obd/dtc.h"
#include "obd/obd_poller.h"
#include "obd/pid_database.h"
#include "ui/display.h"
#include "ui/menu_state.h"

DeviceState deviceState = STATE_SCANNING;
static unsigned long stateEnterTime = 0;
static unsigned long lastTesterPresentTime = 0;
static unsigned long lastDisplayUpdate = 0;
static unsigned long lastStatsMs = 0;

static const char *stateName(DeviceState s)
{
  switch (s)
  {
  case STATE_SCANNING:    return "SCANNING";
  case STATE_CONNECTING:  return "CONNECTING";
  case STATE_INIT:        return "INIT";
  case STATE_ACTIVE:      return "ACTIVE";
  case STATE_WAIT_RESCAN: return "WAIT_RESCAN";
  }
  return "?";
}

static void setState(DeviceState newState)
{
  LOGI("STATE", "%s -> %s", stateName(deviceState), stateName(newState));
  deviceState = newState;
  stateEnterTime = millis();
  if (newState == STATE_INIT)
    adapterInitStart();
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
    switch (adapterInitStep())
    {
    case ADAPTER_INIT_RUNNING:
      break;
    case ADAPTER_INIT_OK:
      setState(STATE_ACTIVE);
      clearPageValues(currentPage);
      resetPollQueue();
      resetLinkMonitor();
      lastPidPollTime = lastTesterPresentTime = millis();
      break;
    case ADAPTER_INIT_FAILED:
      connected = false;
      setState(STATE_WAIT_RESCAN);
      break;
    }
    break;

  case STATE_ACTIVE:
    if (!connected)
    {
      restartScan();
      setState(STATE_SCANNING);
      break;
    }

    if (obdLinkLost())
    {
      LOGW("LINK", "adapter silent, reconnecting");
      bleDisconnect(); // connected=false → следующая итерация уйдёт в restartScan
      break;
    }

    if (now - lastUserActivityTime >= ACTIVE_SLEEP_TIMEOUT_MS)
    {
      goToSleep();
      break;
    }

    checkDtcTimeout();

    if (STATS_INTERVAL_MS > 0 && now - lastStatsMs >= STATS_INTERVAL_MS)
    {
      lastStatsMs = now;
      logPollStats();
    }

    if (now - lastTesterPresentTime >= TESTER_PRESENT_INTERVAL && !isAwaitingPollResponse())
    {
      lastTesterPresentTime = now;
      sendObdRequest("3E00"); // TesterPresent, неблокирующий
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
  LOGI("BOOT", "Gauge BMW, build %s %s, log level %d", __DATE__, __TIME__, LOG_LEVEL);
  LOGI("BOOT", "heap=%u, reset reason=%d", (unsigned)ESP.getFreeHeap(), (int)esp_reset_reason());
  pinMode(LED_PIN, OUTPUT);
  ledOff();
  WiFi.mode(WIFI_OFF);

  initObdDatabase();
  initDisplay();
  showBootLogo();
  initInput();
  bleSetLineHandler(onAdapterLine);
  updateDisplay();

  initBLEScanner();
  restartScan();
  setState(STATE_SCANNING);
}

void loop()
{
  unsigned long now = millis();
  ledOff();

  blePoll(); // разбор принятых от адаптера данных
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
    LOGI("PAGE", "-> %d ('%s') profile='%s'", currentPage,
                  getCurrentPage().label.c_str(), profiles[currentProfile].name);
    if (deviceState == STATE_ACTIVE)
      restartPolling(now);
  }

  runStateMachine(now);
}
