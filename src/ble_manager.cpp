#include "ble_manager.h"
#include "config.h"
#include "obd_parameters.h"

static BLEUUID targetServiceUUID(BLE_SERVICE_UUID);
static BLEUUID targetCharUUID(BLE_CHAR_UUID);

// ИСПРАВЛЕНО: Определение глобальных переменных (без static)
volatile boolean doConnect = false;
volatile boolean connected = false;

static BLEAdvertisedDevice *myDevice = nullptr;
static BLERemoteCharacteristic *pRemoteCharacteristic = nullptr;
static BLEClient *pClient = nullptr;
static esp_ble_addr_type_t vLinkerAddrType = BLE_ADDR_TYPE_PUBLIC;

String vLinkerBuffer = "";
String vLinkerRxLog = "";
String lastVLinkerLine = "";
volatile bool commandReady = false;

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

// Прототип внешней функции парсера из главного файла
void parseVLinkerResponse(String line);

static void notifyCallback(BLERemoteCharacteristic *ch, uint8_t *pData, size_t length, bool isNotify)
{
    for (size_t i = 0; i < length; i++)
    {
        char c = (char)pData[i];

        if (c == '>')
        {
            // Адаптер прислал символ готовности '>', значит ВСЕ кадры (0:, 1: и т.д.) приняты!
            if (vLinkerBuffer.length() > 0)
            {
                vLinkerBuffer.replace(" ", "");
                vLinkerBuffer.trim();

                // Очищаем результирующую строку от служебных индексов кадров ISO-TP
                vLinkerBuffer.replace("0:", "");
                vLinkerBuffer.replace("1:", "");
                vLinkerBuffer.replace("2:", "");
                vLinkerBuffer.replace("3:", "");

                // Передаем в глобальный буфер и отправляем на парсинг одну склеенную Payload-строку!
                lastVLinkerLine = vLinkerBuffer;
                vLinkerRxLog += vLinkerBuffer + "\n";

                parseVLinkerResponse(vLinkerBuffer);

                vLinkerBuffer = ""; // Очищаем рабочий буфер под следующий запрос
            }
            commandReady = true;
        }
        else
        {
            // Накапливаем все прилетающие символы в единый буфер, игнорируя переводы строк,
            // чтобы склеить "0:..." и "1:..." в одно целое
            if (c != '\r' && c != '\n')
            {
                vLinkerBuffer += c;
            }
        }
    }
}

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

void initBLEScanner()
{
    BLEDevice::init("");
    BLEScan *pBLEScan = BLEDevice::getScan();
    pBLEScan->setAdvertisedDeviceCallbacks(new MyAdvertisedDeviceCallbacks());
    pBLEScan->setInterval(1349);
    pBLEScan->setWindow(449);
    pBLEScan->setActiveScan(true);
}

// ============================================================
//  НЕБЛОКИРУЮЩИЙ СКАН: управление циклами сканирования
// ============================================================
static unsigned long scanStartTime = 0;
static bool scanActive = false;

void restartScan()
{
    BLEScan *pBLEScan = BLEDevice::getScan();
    pBLEScan->start(SCAN_TIME_SECONDS, false);
    scanStartTime = millis();
    scanActive = true;
    doConnect = false;
}

bool isScanComplete()
{
    if (!scanActive)
        return true;
    if (doConnect)
    {
        scanActive = false;
        return true;
    }
    if (millis() - scanStartTime >= (SCAN_TIME_SECONDS * 1000UL))
    {
        BLEDevice::getScan()->stop();
        scanActive = false;
        return true;
    }
    return false;
}

// ============================================================
//  НЕБЛОКИРУЮЩЕЕ ПОДКЛЮЧЕНИЕ: попытки с паузами
// ============================================================
static int connectAttempt = 0;
static unsigned long connectPauseStart = 0;
static bool connectInProgress = false;
static bool connectResult = false;

bool isConnectComplete()
{
    return !connectInProgress;
}

bool startBLEConnect()
{
    connectInProgress = true;
    connectAttempt = 0;
    connectResult = false;
    connectPauseStart = 0;
    return true;
}

static bool doSingleConnect()
{
    if (pClient != nullptr)
        pClient = nullptr;
    pClient = BLEDevice::createClient();
    if (!pClient->connect(myDevice->getAddress(), vLinkerAddrType))
        return false;

    BLERemoteService *pRemoteService = pClient->getService(targetServiceUUID);
    if (pRemoteService == nullptr)
    {
        pClient->disconnect();
        return false;
    }

    pRemoteCharacteristic = pRemoteService->getCharacteristic(targetCharUUID);
    if (pRemoteCharacteristic == nullptr)
    {
        pClient->disconnect();
        return false;
    }

    if (pRemoteCharacteristic->canNotify())
        pRemoteCharacteristic->registerForNotify(notifyCallback);
    connected = true;
    return true;
}

// Вызывается в loop() для неблокирующего выполнения попыток подключения
// Возвращает: true если процесс ещё идёт, false если завершился (успех или провал)
bool processConnectAttempts()
{
    if (!connectInProgress)
        return false;

    if (connectPauseStart > 0)
    {
        if (millis() - connectPauseStart < BLE_CONNECT_PAUSE_MS)
            return true; // ещё ждём паузу
        connectPauseStart = 0;
    }

    if (connectAttempt >= BLE_CONNECT_RETRIES)
    {
        connectInProgress = false;
        connectResult = false;
        return false;
    }

    connectAttempt++;
    if (doSingleConnect())
    {
        connectInProgress = false;
        connectResult = true;
        return false;
    }

    if (connectAttempt < BLE_CONNECT_RETRIES)
        connectPauseStart = millis();

    return true; // ещё будут попытки
}

bool getConnectResult()
{
    return connectResult;
}

// ============================================================
//  ОТПРАВКА КОМАНД И ИНИЦИАЛИЗАЦИЯ АДАПТЕРА
// ============================================================
bool sendCommandAndWait(const String &cmd, int timeoutMs)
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
        delay(1);
    return commandReady;
}

bool initVLinkerAdapter()
{
    Serial.println("\n[INIT] === Конфигурация vLinker под блок DME (0x12) ===");
    commandReady = false;
    String rst = "AT Z\r";
    pRemoteCharacteristic->writeValue((uint8_t *)rst.c_str(), rst.length(), false);
    delay(1000);

    sendCommandAndWait("AT E0");
    sendCommandAndWait("AT H0"); // Отключаем заголовки CAN CAN-ID (612F1)

    // ИСПРАВЛЕНО: Включаем автоформатирование ISO-TP, чтобы vLinker САМ убирал "0:" и "1:"
    // и выдавал ESP32 одну склеенную строку полезной нагрузки UDS!
    sendCommandAndWait("AT CAF1");

    sendCommandAndWait("AT S0"); // Пробелы выкл
    sendCommandAndWait("AT L0"); // Переводы строк внутри ответа выкл
    sendCommandAndWait("AT AT 1");
    sendCommandAndWait("AT ST 32");

    sendCommandAndWait("AT PB C1 01");
    sendCommandAndWait("AT SP B");
    sendCommandAndWait("AT BI");
    sendCommandAndWait("AT CM 600");
    sendCommandAndWait("AT CRA 612");
    sendCommandAndWait("AT SH 6F1");
    sendCommandAndWait("AT CEA 12");

    sendCommandAndWait("AT FC SH 6F1");
    sendCommandAndWait("AT FC SD 12300F02");
    sendCommandAndWait("AT FC SM 1");

    if (sendCommandAndWait("1003") && vLinkerRxLog.indexOf("5003") != -1)
    {
        Serial.println("[INIT] >>> СЕССИЯ 10 03 АКТИВИРОВАНА НА МОТОРЕ! <<<");
        return true;
    }
    return false;
}