#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "BLEDevice.h"
#include "esp_sleep.h"

// ============================================================
//  НАСТРОЙКИ ДИСПЛЕЯ
// ============================================================
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
#define SCREEN_ADDRESS 0x3C
#define I2C_SDA 5
#define I2C_SCL 6

// ============================================================
//  ИНДИКАТОРЫ И ВНЕШНИЕ ЭЛЕМЕНТЫ
// ============================================================
#define TOUCH_BUTTON_PIN 4
#define LED_PIN 8        // Встроенный LED ESP32-C3 SuperMini
#define LED_ACTIVE_LOW 1 // 1 = включение низким уровнем (LOW)

#define LED_BLINK_INTERVAL 250 // мс между миганиями

inline void ledOn() { digitalWrite(LED_PIN, LED_ACTIVE_LOW ? LOW : HIGH); }
inline void ledOff() { digitalWrite(LED_PIN, LED_ACTIVE_LOW ? HIGH : LOW); }

// ============================================================
//  BLE КОНСТАНТЫ (vLinker)
// ============================================================
#define BLE_SERVICE_UUID "E7810A71-73AE-499D-8C15-FAA9AEF0C3F2"
#define BLE_CHAR_UUID "BEF8D6C9-9C21-4C9E-B632-BD58C1009F9F"

#define SCAN_TIME_SECONDS 5
#define SLEEP_TIME_SECONDS 5
#define BLE_CONNECT_RETRIES 3
#define BLE_CONNECT_PAUSE_MS 2000

// ============================================================
//  ГЛОБАЛЬНЫЕ ОБЪЕКТЫ
// ============================================================
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

static BLEUUID targetServiceUUID(BLE_SERVICE_UUID);
static BLEUUID targetCharUUID(BLE_CHAR_UUID);

static volatile boolean doConnect = false;
static volatile boolean connected = false;

static BLEAdvertisedDevice *myDevice = nullptr;
static BLERemoteCharacteristic *pRemoteCharacteristic = nullptr;
static BLEClient *pClient = nullptr;
static esp_ble_addr_type_t vLinkerAddrType = BLE_ADDR_TYPE_PUBLIC;

// ============================================================
//  СОСТОЯНИЕ UI И ТАЙМЕРЫ
// ============================================================
String vLinkerBuffer = "";
volatile uint8_t currentPage = 0;
volatile bool pageChanged = false;
volatile unsigned long lastDebounceTime = 0;
const unsigned long debounceDelay = 300;

unsigned long lastPidPollTime = 0;
unsigned long lastTesterPresentTime = 0;
unsigned long lastLedToggleTime = 0;

const unsigned long PID_POLL_INTERVAL = 1500;       // Опрос раз в 1.5 сек
const unsigned long TESTER_PRESENT_INTERVAL = 2000; // Tester Present раз в 2 сек

bool ledBlinkState = false;

// Буферы ответов для синхронизации
String vLinkerRxLog = "";
String lastVLinkerLine = "";
volatile bool commandReady = false; // Флаг готовности адаптера (пришел символ '>')

// ============================================================
//  УТИЛИТЫ HEX
// ============================================================
uint8_t hexToByte(char high, char low)
{
  auto toNibble = [](char c) -> uint8_t
  {
    if (c >= '0' && c <= '9')
      return c - '0';
    if (c >= 'A' && c <= 'F')
      return c - 'A' + 10;
    if (c >= 'a' && c <= 'f')
      return c - 'a' + 10;
    return 0;
  };
  return (toNibble(high) << 4) | toNibble(low);
}

// ============================================================
//  ОПИСАНИЕ ПАРАМЕТРОВ OBD
// ============================================================
struct OBDParameter
{
  String label;
  String pidRequest;
  String responseMarker;
  uint8_t dataLength; // 2 = 2 байта Big-Endian для блока 0x12
  float value;        // Сглаженное значение
  float (*calculate)(uint16_t raw);
};

// Заводская формула BMW для блока 0x12 (подтверждена логами на масле)
float calcTemperature(uint16_t raw) { return (raw * 0.75f) - 48.0f; }

// В главном блоке DME (0x12) оба параметра отдаются в двухбайтовом HEX ( Big-Endian )
OBDParameter obdPages[] = {
    {"COOLANT TEMP", "224300", "624300", 1, -999.0, calcTemperature},
    {"OIL TEMP", "224402", "624402", 2, -999.0, calcTemperature}};

const uint8_t totalPages = sizeof(obdPages) / sizeof(OBDParameter);

// ============================================================
//  НЕБЛОКИРУЮЩИЙ БЛИНКЕР (Для Loop/Setup)
// ============================================================
void updateLedBlink()
{
  unsigned long now = millis();
  if (now - lastLedToggleTime >= LED_BLINK_INTERVAL)
  {
    lastLedToggleTime = now;
    ledBlinkState = !ledBlinkState;
    if (ledBlinkState)
      ledOn();
    else
      ledOff();
  }
}

// ============================================================
//  ПРЕРЫВАНИЕ КНОПКИ
// ============================================================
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

// ============================================================
//  ДИСПЛЕЙ
// ============================================================
void updateDisplay(String status, String label, float val)
{
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print(status);

  display.setCursor(0, 12);
  display.print(label);

  display.setCursor(0, 32);
  if (val < -200.0)
  {
    display.setTextSize(2);
    display.print("WAIT DATA");
  }
  else
  {
    display.setTextSize(3);
    display.print(val, 1);
    display.setTextSize(2);
    display.print(" C");
  }
  display.display();
}

void goToSleep()
{
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 20);
  display.print("SLEEP 15s...");
  display.display();
  delay(1000);

  esp_sleep_enable_timer_wakeup(SLEEP_TIME_SECONDS * 1000000ULL);
  esp_deep_sleep_start();
}

// ============================================================
//  ПАРСЕР ОТВЕТОВ vLINKER (Двухбайтовый для AT H0 Payload)
// ============================================================
void parseVLinkerResponse(String line)
{
  line.replace(" ", "");
  line.trim();
  if (line.length() == 0) return;

  if (line.indexOf("STOPPED") != -1 || line.indexOf("NODATA") != -1 ||
      line.indexOf("ERROR") != -1 || line.indexOf("?") != -1) {
    return;
  }

  for (uint8_t i = 0; i < totalPages; i++) {
    int index = line.indexOf(obdPages[i].responseMarker);
    if (index == -1) continue;

    Serial.printf("\n[ПАРСЕР] === Анализ ответа для %s ===\n", obdPages[i].label.c_str());
    Serial.printf("[ПАРСЕР] Полная строка от блока: '%s'\n", line.c_str());

    int dataStart = index + obdPages[i].responseMarker.length();
    String rawDataStr = line.substring(dataStart);
    Serial.printf("[ПАРСЕР] Выделенные байты данных (HEX): '%s'\n", rawDataStr.c_str());

    // Расчет "на лету" для логов (даже если сработает защита длины)
    if (rawDataStr.length() >= 2) {
      uint8_t tempB1 = hexToByte(rawDataStr[0], rawDataStr[1]);
      float emergencyCalc = 0;
      
      if (rawDataStr.length() >= 4) {
        uint8_t tempB2 = hexToByte(rawDataStr[2], rawDataStr[3]);
        emergencyCalc = (((uint16_t)tempB1 << 8) | tempB2) * 0.75f - 48.0f;
        Serial.printf("[ПАРСЕР] Предварительный 2-байтовый расчет: %.2f C\n", emergencyCalc);
      } else {
        emergencyCalc = tempB1 * 0.75f - 48.0f;
        Serial.printf("[ПАРСЕР] Предварительный 1-байтовый расчет: %.2f C\n", emergencyCalc);
      }
    }

    // --- Официальная проверка длины для вывода на OLED экран ---
    if (line.length() < (dataStart + (obdPages[i].dataLength * 2))) {
      Serial.printf("[ПАРСЕР ERR] Длина HEX меньше требуемых %d байт! Данные пропущены для OLED.\n", obdPages[i].dataLength);
      Serial.println("[ПАРСЕР] =====================================\n");
      break;
    }

    uint16_t rawValue = 0;

    if (obdPages[i].dataLength == 2) {
      uint8_t b1 = hexToByte(line[dataStart],     line[dataStart + 1]);
      uint8_t b2 = hexToByte(line[dataStart + 2], line[dataStart + 3]);
      rawValue = ((uint16_t)b1 << 8) | b2;
    } 
    else if (obdPages[i].dataLength == 1) {
      rawValue = hexToByte(line[dataStart], line[dataStart + 1]);
    }

    float newVal = obdPages[i].calculate(rawValue);

    // Сглаживание скользящим средним
    if (obdPages[i].value < -200.0f) {
      obdPages[i].value = newVal;
    } else {
      obdPages[i].value = 0.8f * obdPages[i].value + 0.2f * newVal;
    }

    Serial.printf("[ПАРСЕР УСПЕХ] Готовое сглаженное значение: %.1f C\n", obdPages[i].value);
    Serial.println("[ПАРСЕР] =====================================\n");

    if (i == currentPage) {
      updateDisplay("BMW F30 OBD", obdPages[currentPage].label, obdPages[currentPage].value);
    }

    break;
  }
}

// ============================================================
//  NOTIFY CALLBACK (Синхронизирован по символу '>')
// ============================================================
static void notifyCallback(BLERemoteCharacteristic *ch, uint8_t *pData, size_t length, bool isNotify)
{
  for (size_t i = 0; i < length; i++)
  {
    char c = (char)pData[i];

    if (c == '>')
    {
      commandReady = true; // Адаптер завершил вывод фрейма CAN
    }

    if (c == '\r' || c == '\n')
    {
      if (vLinkerBuffer.length() > 0)
      {
        lastVLinkerLine = vLinkerBuffer;
        vLinkerRxLog += vLinkerBuffer + "\n";
        parseVLinkerResponse(vLinkerBuffer);
        vLinkerBuffer = "";
      }
    }
    else if (c != '>')
    {
      vLinkerBuffer += c;
    }
  }
}

// ============================================================
//  ПОИСК vLINKER ПО BLE
// ============================================================
const char *vLinkerNames[] = {"vLinker BM-IOS", "vLinker BM+", "vLinker BM", "vLinker FD", "vLinker MC"};

class MyAdvertisedDeviceCallbacks : public BLEAdvertisedDeviceCallbacks
{
  void onResult(BLEAdvertisedDevice advertisedDevice)
  {
    String deviceName = advertisedDevice.getName().c_str();
    bool matched = false;

    for (const char *target : vLinkerNames)
    {
      if (deviceName == target)
      {
        matched = true;
        break;
      }
    }
    if (!matched && (deviceName.indexOf("vLinker") != -1 || deviceName.indexOf("VLINKER") != -1))
    {
      matched = true;
    }

    if (matched)
    {
      vLinkerAddrType = advertisedDevice.getAddressType();
      BLEDevice::getScan()->stop();
      myDevice = new BLEAdvertisedDevice(advertisedDevice);
      doConnect = true;
    }
  }
};

bool connectToServer()
{
  if (pClient != nullptr)
  {
    if (pClient->isConnected())
      pClient->disconnect();
    pClient = nullptr;
  }

  pClient = BLEDevice::createClient();
  if (pClient == nullptr)
    return false;

  if (!pClient->connect(myDevice->getAddress(), vLinkerAddrType))
  {
    pClient = nullptr;
    return false;
  }

  BLERemoteService *pRemoteService = pClient->getService(targetServiceUUID);
  if (pRemoteService == nullptr)
  {
    pClient->disconnect();
    pClient = nullptr;
    return false;
  }
  pRemoteCharacteristic = pRemoteService->getCharacteristic(targetCharUUID);
  if (pRemoteCharacteristic == nullptr)
  {
    pClient->disconnect();
    pClient = nullptr;
    return false;
  }
  if (pRemoteCharacteristic->canNotify())
  {
    pRemoteCharacteristic->registerForNotify(notifyCallback);
  }
  connected = true;
  return true;
}
// ============================================================
//  СИНХРОННАЯ ОТПРАВКА КОМАНДЫ (Защита от наложения STOPPED)
// ============================================================
bool sendCommandAndWait(const String &cmd, int timeoutMs = 1500)
{
  if (!connected || pRemoteCharacteristic == nullptr)
    return false;
  commandReady = false;
  vLinkerRxLog = "";
  String payload = cmd + "\r";
  Serial.printf("[TX -> vLinker]: '%s'\n", cmd.c_str());
  pRemoteCharacteristic->writeValue((uint8_t *)payload.c_str(), payload.length(), false);
  unsigned long start = millis();
  while (!commandReady && (millis() - start < timeoutMs))
  {
    delay(1); // Даем ядру обработать BLE-стек прерываний
  }
  if (!commandReady)
  {
    Serial.printf("[TIMEOUT] Нет ответа '>' на команду: '%s'\n", cmd.c_str());
    return false;
  }
  return true;
}
// ============================================================
//  ИНИЦИАЛИЗАЦИЯ vLINKER ПО НАШЕМУ ФИЗИЧЕСКОМУ МЕТОДУ (DME 0x12)
// ============================================================
bool initVLinkerAdapter()
{
  Serial.println("\n[INIT] === Конфигурация vLinker под блок DME (0x12) ===");
  commandReady = false;
  String rst = "AT Z\r";
  pRemoteCharacteristic->writeValue((uint8_t *)rst.c_str(), rst.length(), false);
  delay(1000);
  sendCommandAndWait("AT E0");
  sendCommandAndWait("AT H0"); // ИСПРАВЛЕНО: Заголовки выкл для получения чистого payload
  sendCommandAndWait("AT S0");
  sendCommandAndWait("AT L0");
  sendCommandAndWait("AT AT 2");
  sendCommandAndWait("AT ST FF");
  // Протокол B (User CAN) — единственный рабочий профиль для шлюза F30
  sendCommandAndWait("AT PB C1 01");
  sendCommandAndWait("AT SP B");
  sendCommandAndWait("AT BI");
  sendCommandAndWait("AT CM 600");
  // Настройка жесткой адресации под мотор (0x12)
  sendCommandAndWait("AT CRA 612");
  sendCommandAndWait("AT SH 6F1");
  sendCommandAndWait("AT CEA 12");
  // ИСПРАВЛЕНО: Синхронизированный Flow Control транспортного уровня под мотор
  sendCommandAndWait("AT FC SH 6F1");
  sendCommandAndWait("AT FC SD 12300F02");
  sendCommandAndWait("AT FC SM 1");
  Serial.println("[INIT] Открываем расширенную сессию UDS 10 03...");
  if (sendCommandAndWait("1003"))
  {
    if (vLinkerRxLog.indexOf("5003") != -1)
    {
      Serial.println("[INIT] >>> СЕССИЯ 10 03 УСПЕШНО АКТИВИРОВАНА НА МОТОРЕ! <<<");
      return true;
    }
  }
  Serial.println("[INIT] Ошибка: DME не открыл сессию 10 03.");
  return false;
}
// ============================================================
//  SETUP
// ============================================================
void setup()
{
  delay(1500);
  Serial.begin(115200);
  Serial.println("\n--- ИНИЦИАЛИЗАЦИЯ СИСТЕМЫ ---");
  pinMode(LED_PIN, OUTPUT);
  ledOff();
  Wire.begin(I2C_SDA, I2C_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS))
  {
    for (;;)
      ;
  }
  updateDisplay("STARTING...", obdPages[currentPage].label, obdPages[currentPage].value);
  delay(500);
  pinMode(TOUCH_BUTTON_PIN, INPUT_PULLDOWN);
  attachInterrupt(digitalPinToInterrupt(TOUCH_BUTTON_PIN), handleButtonPress, RISING);
  BLEDevice::init("");
  BLEScan *pBLEScan = BLEDevice::getScan();
  pBLEScan->setAdvertisedDeviceCallbacks(new MyAdvertisedDeviceCallbacks());
  pBLEScan->setInterval(1349);
  pBLEScan->setWindow(449);
  pBLEScan->setActiveScan(true);
  updateDisplay("SCANNING...", obdPages[currentPage].label, obdPages[currentPage].value);
  int scanRound = 0;
  while (!doConnect)
  {
    scanRound++;
    Serial.printf("[BLE] Поиск адаптера vLinker, раунд #%d...\n", scanRound);
    pBLEScan->start(SCAN_TIME_SECONDS, false);
    unsigned long scanEnd = millis() + (SCAN_TIME_SECONDS * 1000UL);
    while (millis() < scanEnd && !doConnect)
    {
      updateLedBlink(); // Мигаем диодом, пока ищем Bluetooth
      delay(20);
    }
  }
  Serial.println("[BLE] Адаптер найден. Переходим к подключению.");
}
// ============================================================
//  LOOP
// ============================================================
void loop()
{
  unsigned long currentMillis = millis();
  // Логика состояния индикаторного светодиода
  if (!connected)
  {
    updateLedBlink();
  }
  else
  {
    ledOn(); // Горит стабильно — связь и опрос активны
  }
  // --- Подключение к серверу vLinker ---
  if (doConnect)
  {
    updateDisplay("CONNECTING...", obdPages[currentPage].label, obdPages[currentPage].value);
    bool ok = false;
    for (int attempt = 1; attempt <= BLE_CONNECT_RETRIES && !ok; attempt++)
    {
      ok = connectToServer();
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
      updateDisplay("CONNECTED", obdPages[currentPage].label, obdPages[currentPage].value);
      lastPidPollTime = millis();
      lastTesterPresentTime = millis();
    }
    else
    {
      Serial.println("[SYSTEM] Ошибка подключения. Уходим в сон.");
      goToSleep();
    }
    doConnect = false;
  }
  // --- Основной цикл опроса (UDS сессия активна) ---
  if (connected)
  {
    // Мгновенная отрисовка нового экрана при клике по сенсорной кнопке
    if (pageChanged)
    {
      pageChanged = false;
      Serial.printf("[UI] Смена экрана -> %s\n", obdPages[currentPage].label.c_str());
      updateDisplay("BMW F30 OBD", obdPages[currentPage].label, obdPages[currentPage].value);
      // Внеочередной мгновенный запрос нового PID
      sendCommandAndWait(obdPages[currentPage].pidRequest.c_str());
      lastPidPollTime = currentMillis;
    }
    // 1. Фоновое удержание расширенной сессии 10 03 (Tester Present)
    if (currentMillis - lastTesterPresentTime >= TESTER_PRESENT_INTERVAL)
    {
      lastTesterPresentTime = currentMillis;
      sendCommandAndWait("3E00"); // Сигнализируем ЭБУ, что тестер на связи
    }
    // 2. Штатный опрос текущего параметра по таймеру
    if (currentMillis - lastPidPollTime >= PID_POLL_INTERVAL)
    {
      lastPidPollTime = currentMillis;
      Serial.printf("\n--- Опрос параметра: %s ---\n", obdPages[currentPage].label.c_str());
      sendCommandAndWait(obdPages[currentPage].pidRequest.c_str());
    }
  }
}