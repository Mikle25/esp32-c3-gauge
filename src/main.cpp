#include "hal/log.h"
#include <Arduino.h>
#include <WiFi.h>
#include <esp_ota_ops.h>
#include "app/device_state.h"
#include "app/fake_car.h"
#include "app/input_handler.h"
#include "app/power.h"
#include "app/serial_cli.h"
#include "ble/ble_transport.h"
#include "ble/vlinker_adapter.h"
#include "config/hardware_config.h"
#include "config/timing_config.h"
#include "data/profiles.h"
#include "hal/led.h"
#include "config/log_config.h"
#include "health/health_monitor.h"
#include "obd/dtc.h"
#include "obd/engine_state.h"
#include "obd/obd_poller.h"
#include "obd/pid_database.h"
#include "trip/trip_log.h"
#include "ui/display.h"
#include "ui/menu_state.h"
#include "update/wifi_store.h"

DeviceState deviceState = STATE_SCANNING;
static unsigned long stateEnterTime = 0;
static unsigned long lastActiveMs = 0; // последний момент, когда связь с адаптером была в состоянии ACTIVE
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
      resetLinkMonitor();
      pollerOnConnected(millis());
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

    lastActiveMs = now;

    // Сон: двигатель заглушен давно и с прибором никто не взаимодействует.
    // (Раньше засыпали после часа без нажатий кнопок — в том числе во время поездки.)
    if (engineState(now) == ENGINE_OFF && engineOffForMs(now) >= ENGINE_OFF_SLEEP_MS &&
        now - lastUserActivityTime >= ENGINE_OFF_SLEEP_MS)
    {
      LOGI("POWER", "engine off for %lu s, sleeping", (unsigned long)(engineOffForMs(now) / 1000));
      goToSleep();
      break;
    }

    checkDtcTimeout();

    if (STATS_INTERVAL_MS > 0 && now - lastStatsMs >= STATS_INTERVAL_MS)
    {
      lastStatsMs = now;
      logPollStats();
    }

    pollerTick(now);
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

// Откат: новая прошивка подтверждается, только проработав это время без падений.
// Иначе после перезагрузки загрузчик вернёт предыдущую.
extern "C" bool verifyRollbackLater() { return true; }

static void confirmFirmware(unsigned long now)
{
  static bool confirmed = false;
  if (!confirmed && now >= FIRMWARE_CONFIRM_MS)
  {
    confirmed = true;
    esp_ota_mark_app_valid_cancel_rollback(); // для прошитой по USB ничего не меняет
  }
}

void setup()
{
  setCpuFrequencyMhz(CPU_MHZ);
  Serial.begin(115200);
  delay(BOOT_SERIAL_WAIT_MS);
  LOGI("BOOT", "Gauge BMW, build %s %s, log level %d", __DATE__, __TIME__, LOG_LEVEL);
  LOGI("BOOT", "heap=%u, reset reason=%d", (unsigned)ESP.getFreeHeap(), (int)esp_reset_reason());
  pinMode(LED_PIN, OUTPUT);
  ledOff();
  WiFi.persistent(false); // сети храним сами (wifi_store), библиотеке писать их во флеш незачем
  WiFi.mode(WIFI_OFF);

  initProfiles(); // до initObdDatabase: тот берёт PID со страниц
  initObdDatabase();
  pollerInit();
  engineStateInit();
  healthInit();
  tripInit();
  serialCliInit();
  wifiSeed();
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
                  getCurrentPage().label, profiles[currentProfile].name);
    if (deviceState == STATE_ACTIVE)
    {
      clearPageValues(currentPage);
      pollerPageChanged();
    }
  }

  if (fakeCarOn())
    fakeCarTick(now);
  else
    runStateMachine(now);

  // Нет связи с адаптером слишком долго (машины рядом нет): уходим в сон вместо вечного сканирования
  if (deviceState != STATE_ACTIVE)
  {
    unsigned long ref = lastActiveMs > lastUserActivityTime ? lastActiveMs : lastUserActivityTime;
    if (now - ref >= NO_LINK_SLEEP_MS)
    {
      LOGI("POWER", "no link for %lu s, sleeping", (unsigned long)((now - ref) / 1000));
      goToSleep();
    }
  }

  healthTick(now);
  profilesTick(now);
  tripTick(now);
  serialCliPoll();
  confirmFirmware(now);
  delay(LOOP_IDLE_MS); // даём процессору спать, а не крутиться вхолостую
}
