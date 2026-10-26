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
unsigned long lastUserActivityTime = 0; // таймер бездействия для автосна

// Конечный автомат устройства
DeviceState deviceState = STATE_SCANNING;
unsigned long stateEnterTime = 0; // время входа в текущее состояние (для таймаутов)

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

  // GPIO7 не является RTC-пином ESP32-C3, поэтому deep-sleep wakeup от него
  // не срабатывает. Используем light sleep, где пробуждение по любому GPIO
  // работает через gpio_wakeup_enable + esp_sleep_enable_gpio_wakeup.
  gpio_wakeup_enable((gpio_num_t)TOUCH_BUTTON_PIN, GPIO_INTR_HIGH_LEVEL);
  esp_sleep_enable_gpio_wakeup();
  esp_light_sleep_start();

  // После пробуждения выполняем полный перезапуск (поведение как после deep sleep)
  esp_restart();
}

static bool initDone = false; // флаг однократной инициализации адаптера

// Переход в новое состояние конечного автомата
void setState(DeviceState newState)
{
  deviceState = newState;
  stateEnterTime = millis();
  // Сбрасываем флаг init при новом цикле подключения
  if (newState == STATE_CONNECTING)
    initDone = false;
  // updateDisplay(); // перерисовка при смене состояния
}

void setup()
{
  delay(1500);
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  ledOff();
  WiFi.mode(WIFI_OFF);

  // Инициализируем базу данных в ОЗУ в первую очередь!
  initObdDatabase();

  initDisplay();
  showBootLogo(); // Показывает логотип на 2 секунды

  pinMode(TOUCH_BUTTON_PIN, INPUT_PULLDOWN);
  attachInterrupt(digitalPinToInterrupt(TOUCH_BUTTON_PIN), handleButtonPress, RISING);

  updateDisplay(); // Теперь отработает корректно и отрисует первый экран "DRIVE INFO"
  initBLEScanner();
  restartScan();
  setState(STATE_SCANNING);
}

static unsigned long lastDisplayUpdate = 0;
static const unsigned long DISPLAY_FRAME_MS = 33; // ~30 FPS

void loop()
{

  unsigned long currentMillis = millis();

  // === ОБЩИЕ ДЕЙСТВИЯ ДЛЯ ВСЕХ СОСТОЯНИЙ ===
  // LED выключен всегда (не мешает водителю)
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
      lastUserActivityTime = currentMillis; // сброс таймера бездействия
    }
  }

  // Стабильная перерисовка для плавной анимации статус-бара
  if (currentMillis - lastDisplayUpdate >= DISPLAY_FRAME_MS)
  {
    lastDisplayUpdate = currentMillis;
    updateDisplay();
  }

  // Обработка переключения страниц (работает всегда)
  if (pageChanged)
  {
    pageChanged = false;
    // ===== DIAG: смена страницы =====
    Serial.printf("\n[PAGE] -> %d ('%s') state=%d\n",
                  currentPage, displayPages[currentPage].label.c_str(),
                  (int)deviceState);
    // ================================

    if (deviceState == STATE_ACTIVE)
    {
      sendCurrentPageGrouped();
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
    if (isScanComplete())
    {
      // isScanComplete() останавливает скан, doConnect уже установлен колбэком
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
    // Вызываем initVLinkerAdapter() только ОДИН раз при входе в состояние
    if (!initDone)
    {
      initDone = true;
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
    }
    break;
  }

  case STATE_ACTIVE:
  {
    // Соединение оборвалось — переходим на новый цикл сканирования
    if (!connected)
    {
      restartScan();
      setState(STATE_SCANNING);
      break;
    }

    // Автосон: 5 минут без нажатий → deep sleep
    if (currentMillis - lastUserActivityTime >= ACTIVE_SLEEP_TIMEOUT_MS)
    {
      goToSleep();
      break;
    }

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
      // ===== DIAG: опрос реально идёт =====
      Serial.printf("[POLL] t=%lu page='%s' (grouped)\n",
                    currentMillis, displayPages[currentPage].label.c_str());
      // ====================================
      sendCurrentPageGrouped();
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