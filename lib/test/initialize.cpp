#include <Arduino.h>
#include "BLEDevice.h"

// ============================================================
//  ИНДИКАТОРНЫЙ СВЕТОДИОД (ESP32-C3 SuperMini, GPIO8)
// ============================================================
#define LED_PIN 8
#define LED_ACTIVE_LOW 1
#define LED_BLINK_INTERVAL 250

inline void ledOn() { digitalWrite(LED_PIN, LED_ACTIVE_LOW ? LOW : HIGH); }
inline void ledOff() { digitalWrite(LED_PIN, LED_ACTIVE_LOW ? HIGH : LOW); }

// ============================================================
//  BLE КОНСТАНТЫ
// ============================================================
#define BLE_SERVICE_UUID "E7810A71-73AE-499D-8C15-FAA9AEF0C3F2"
#define BLE_CHAR_UUID "BEF8D6C9-9C21-4C9E-B632-BD58C1009F9F"

#define SCAN_TIME_SECONDS 5
#define BLE_CONNECT_RETRIES 3
#define BLE_CONNECT_PAUSE_MS 2000

static BLEUUID targetServiceUUID(BLE_SERVICE_UUID);
static BLEUUID targetCharUUID(BLE_CHAR_UUID);

static volatile boolean doConnect = false;
static volatile boolean connected = false;

static BLEAdvertisedDevice *myDevice = nullptr;
static BLERemoteCharacteristic *pRemoteCharacteristic = nullptr;
static BLEClient *pClient = nullptr;
static esp_ble_addr_type_t vLinkerAddrType = BLE_ADDR_TYPE_PUBLIC;

// Буферы
String vLinkerBuffer = "";
String vLinkerRxLog = "";
String lastVLinkerLine = "";
volatile bool commandReady = false; // Флаг готовности адаптера (пришел символ '>')

// Таймеры
unsigned long lastPidPollTime = 0;
unsigned long lastTesterPresentTime = 0;
unsigned long lastLedToggleTime = 0;

const unsigned long PID_POLL_INTERVAL = 1500;
const unsigned long TESTER_PRESENT_INTERVAL = 2000;

bool ledBlinkState = false;

// Константы под блок DME (0x12)
const String PID_REQUEST = "224402";
const String RESPONSE_MARKER = "624402";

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
//  NOTIFY CALLBACK
// ============================================================
static void notifyCallback(BLERemoteCharacteristic *ch, uint8_t *pData, size_t length, bool isNotify)
{
  for (size_t i = 0; i < length; i++)
  {
    char c = (char)pData[i];

    if (c == '>')
    {
      commandReady = true; // Адаптер закончил вывод данных CAN шины
    }

    if (c == '\r' || c == '\n')
    {
      if (vLinkerBuffer.length() > 0)
      {
        vLinkerBuffer.replace(" ", "");
        vLinkerBuffer.trim();
        lastVLinkerLine = vLinkerBuffer;
        vLinkerRxLog += vLinkerBuffer + "\n";
        Serial.printf("[RAW FROM vLINKER]: '%s'\n", vLinkerBuffer.c_str());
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
//  СИНХРОННАЯ ОТПРАВКА КОМАНДЫ С ОЖИДАНИЕМ ГОТОВНОСТИ '>'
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
    delay(1);
  }

  if (!commandReady)
  {
    Serial.printf("[TIMEOUT] vLinker не вернул '>' на команду: '%s'\n", cmd.c_str());
    return false;
  }
  return true;
}

// ============================================================
//  ИНИЦИАЛИЗАЦИЯ vLINKER С ФИКСАЦИЕЙ НА DME (0x12)
// ============================================================
bool initVLinkerAdapter()
{
  Serial.println("\n[INIT] === Настройка под блок DME (0x12) ===");

  // Аппаратный сброс vLinker
  commandReady = false;
  String rst = "AT Z\r";
  pRemoteCharacteristic->writeValue((uint8_t *)rst.c_str(), rst.length(), false);
  delay(1000);

  sendCommandAndWait("AT E0");
  sendCommandAndWait("AT H0"); // Отключаем заголовки CAN для получения Payload
  sendCommandAndWait("AT S0");
  sendCommandAndWait("AT L0");
  sendCommandAndWait("AT AT 2");
  sendCommandAndWait("AT ST FF");

  // Протокол B (User CAN)
  sendCommandAndWait("AT PB C1 01");
  sendCommandAndWait("AT SP B");
  sendCommandAndWait("AT BI");
  sendCommandAndWait("AT CM 600");

  // Адресация главного моторного блока 0x12
  sendCommandAndWait("AT CRA 612");
  sendCommandAndWait("AT SH 6F1");
  sendCommandAndWait("AT CEA 12");

  // Настройка Flow Control транспортного уровня ISO-TP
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
  Serial.println("[INIT] Ошибка открытия сессии UDS.");
  return false;
}

// ============================================================
//  ОБНОВЛЕННЫЙ ДВУХБАЙТОВЫЙ ПАРСЕР МАСЛА
// ============================================================
void parseOilTemperature(String line)
{
  int index = line.indexOf(RESPONSE_MARKER);
  if (index == -1)
    return;

  int dataStart = index + RESPONSE_MARKER.length();

  // ИСПРАВЛЕНО: Для блока 0x12 считываем 2 байта данных (4 HEX-символа)
  if (line.length() >= (dataStart + 4))
  {
    uint8_t b1 = hexToByte(line[dataStart], line[dataStart + 1]);
    uint8_t b2 = hexToByte(line[dataStart + 2], line[dataStart + 3]);

    // Склеиваем байты в 16-битное число (Big-Endian)
    uint16_t rawValue = ((uint16_t)b1 << 8) | b2;

    // Заводская формула BMW со скриншота: 0.75 * raw - 48
    float temperature = (rawValue * 0.75f) - 48.0f;

    Serial.printf(">>>> [ДАННЫЕ МОТОРА] Температура масла DME: %.2f °C (Сырой HEX: 0x%04X, raw=%u) <<<<\n",
                  temperature, rawValue, rawValue);
  }
}

// ============================================================
//  BLE СВЯЗЬ
// ============================================================
class MyAdvertisedDeviceCallbacks : public BLEAdvertisedDeviceCallbacks
{
  void onResult(BLEAdvertisedDevice advertisedDevice)
  {
    String deviceName = advertisedDevice.getName().c_str();
    if (deviceName.indexOf("vLinker") != -1 || deviceName.indexOf("VLINKER") != -1)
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
    pClient = nullptr;
  pClient = BLEDevice::createClient();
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

void setup()
{
  delay(1500);
  Serial.begin(115200);
  Serial.println("\n=== СТАРТ ЧИСТОВОГО МОНИТОРА ДВИГАТЕЛЯ BMW F30 ===");

  pinMode(LED_PIN, OUTPUT);
  ledOff();

  BLEDevice::init("");
  BLEScan *pBLEScan = BLEDevice::getScan();
  pBLEScan->setAdvertisedDeviceCallbacks(new MyAdvertisedDeviceCallbacks());
  pBLEScan->setInterval(1349);
  pBLEScan->setWindow(449);
  pBLEScan->setActiveScan(true);

  int scanRound = 0;
  while (!doConnect)
  {
    scanRound++;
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

  // Индикация LED статус-контроля
  if (!connected)
  {
    if (currentMillis - lastLedToggleTime >= LED_BLINK_INTERVAL)
    {
      lastLedToggleTime = currentMillis;
      ledBlinkState = !ledBlinkState;
      if (ledBlinkState)
        ledOn();
      else
        ledOff();
    }
  }
  else
  {
    ledOn();
  }

  if (doConnect)
  {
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
      lastPidPollTime = millis();
      lastTesterPresentTime = millis();
    }
    else
    {
      Serial.println("[ERR] Ошибка инициализации сессии ЭБУ.");
      connected = false;
      while (1)
      {
        updateLedBlink();
        delay(20);
      }
    }
    doConnect = false;
  }

  if (connected)
  {
    // 1. Синхронное удержание сессии UDS 10 03 (Tester Present)
    if (currentMillis - lastTesterPresentTime >= TESTER_PRESENT_INTERVAL)
    {
      lastTesterPresentTime = currentMillis;
      sendCommandAndWait("3E00");
    }

    // 2. Синхронный циклический опрос температуры масла из DME
    if (currentMillis - lastPidPollTime >= PID_POLL_INTERVAL)
    {
      lastPidPollTime = currentMillis;

      Serial.println("\n--- Запрос температуры масла из DME (22 44 02) ---");
      if (sendCommandAndWait(PID_REQUEST))
      {
        if (lastVLinkerLine.length() > 0)
        {
          parseOilTemperature(lastVLinkerLine);
        }
      }
    }
  }
}