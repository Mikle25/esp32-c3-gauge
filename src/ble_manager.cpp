#include "ble_manager.h"
#include "config.h"
#include "obd_parameters.h"

static BLEUUID advertiseUUID(BLE_ADVERTISE_UUID);
static BLEUUID targetServiceUUID(BLE_SERVICE_UUID);
static BLEUUID targetCharUUID(BLE_CHAR_UUID);

volatile boolean doConnect = false;
volatile boolean connected = false;

static BLEAdvertisedDevice *myDevice = nullptr;
static BLERemoteCharacteristic *pRemoteCharacteristic = nullptr;
static BLEClient *pClient = nullptr;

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

void parseVLinkerResponse(String line);

// ============================================================
//  NOTIFY CALLBACK: приём данных от vLinker
// ============================================================
static void notifyCallback(BLERemoteCharacteristic *ch, uint8_t *pData, size_t length, bool isNotify)
{
    for (size_t i = 0; i < length; i++)
    {
        char c = (char)pData[i];

        if (c == '>')
        {
            if (vLinkerBuffer.length() > 0)
            {
                // ===== DIAG: сырой ответ ДО какой-либо обработки =====
                Serial.printf("[RAW] len=%d '%s'\n",
                              vLinkerBuffer.length(), vLinkerBuffer.c_str());
                // =====================================================
                vLinkerBuffer.replace(" ", "");
                vLinkerBuffer.trim();
                vLinkerBuffer.replace("0:", "");
                vLinkerBuffer.replace("1:", "");
                vLinkerBuffer.replace("2:", "");
                vLinkerBuffer.replace("3:", "");

                lastVLinkerLine = vLinkerBuffer;
                vLinkerRxLog += vLinkerBuffer + "\n";

                Serial.printf("[RX] len=%d raw='%s'\n", vLinkerBuffer.length(), vLinkerBuffer.c_str());

                parseVLinkerResponse(vLinkerBuffer);
                vLinkerBuffer = "";
            }
            commandReady = true;
        }
        else
        {
            if (c != '\r' && c != '\n')
                vLinkerBuffer += c;
        }
    }
}

// ============================================================
//  CLIENT CALLBACK: реакция на дисконнект
// ============================================================
class MyClientCallback : public BLEClientCallbacks
{
    void onConnect(BLEClient *c) {}
    void onDisconnect(BLEClient *c)
    {
        connected = false;
        doConnect = false;
        myDevice = nullptr;
        pRemoteCharacteristic = nullptr;
        commandReady = false;
        vLinkerBuffer = "";
        Serial.println("[BLE]: device disconnected");
    }
};

// ============================================================
//  SCAN CALLBACK: поиск vLinker по advertise UUID (18F0)
// ============================================================
class MyAdvertisedDeviceCallbacks : public BLEAdvertisedDeviceCallbacks
{
    void onResult(BLEAdvertisedDevice adv)
    {
        if (adv.haveServiceUUID() && adv.getServiceUUID().equals(advertiseUUID))
        {
            BLEDevice::getScan()->stop();
            if (myDevice != nullptr)
                delete myDevice;
            myDevice = new BLEAdvertisedDevice(adv);
            doConnect = true;
            Serial.printf("[BLE SCAN] >>> vLinker found, RSSI=%d\n", adv.getRSSI());
        }
    }
};

// ============================================================
//  ИНИЦИАЛИЗАЦИЯ BLE-СКАНЕРА
// ============================================================
void initBLEScanner()
{
    BLEDevice::init("");
    BLEDevice::setPower(ESP_PWR_LVL_N3);
    BLEScan *pBLEScan = BLEDevice::getScan();
    pBLEScan->setAdvertisedDeviceCallbacks(new MyAdvertisedDeviceCallbacks());
    pBLEScan->setInterval(1349);
    pBLEScan->setWindow(449);
    pBLEScan->setActiveScan(true);
}

// ============================================================
//  НЕБЛОКИРУЮЩИЙ СКАН
// ============================================================
static unsigned long scanStartTime = 0;
static bool scanActive = false;
static volatile bool scanComplete = false;

static void onScanComplete(BLEScanResults results)
{
    scanComplete = true;
}

void restartScan()
{
    // Останавливаем предыдущий скан если активен
    if (scanActive)
    {
        BLEDevice::getScan()->stop();
        scanActive = false;
    }
    // Удаляем старые объекты
    if (myDevice != nullptr)
    {
        delete myDevice;
        myDevice = nullptr;
    }
    if (pClient != nullptr)
    {
        delete pClient;
        pClient = nullptr;
    }
    pRemoteCharacteristic = nullptr;
    connected = false;
    doConnect = false;

    scanComplete = false;
    BLEScan *pBLEScan = BLEDevice::getScan();
    pBLEScan->start(SCAN_TIME_SECONDS, onScanComplete, false);
    scanStartTime = millis();
    scanActive = true;
    Serial.println("[BLE]: scanning...");
}

bool isScanComplete()
{
    if (!scanActive)
        return true;
    // vLinker найден колбэком — скан уже остановлен
    if (doConnect)
    {
        scanActive = false;
        return true;
    }
    // Скан завершён самой библиотекой (колбэк onScanComplete)
    if (scanComplete)
    {
        scanActive = false;
        return true;
    }
    // Запасной таймаут на случай, если колбэк не пришёл
    if (millis() - scanStartTime >= (SCAN_TIME_SECONDS * 1000UL))
    {
        BLEDevice::getScan()->stop();
        scanActive = false;
        scanComplete = true;
        return true;
    }
    return false;
}

// ============================================================
//  НЕБЛОКИРУЮЩЕЕ ПОДКЛЮЧЕНИЕ
// ============================================================
static int connectAttempt = 0;
static unsigned long connectPauseStart = 0;
static bool connectInProgress = false;
static bool connectResult = false;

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
    {
        pClient->disconnect();
        delete pClient;
        pClient = nullptr;
    }
    Serial.println("[CONNECT] Creating BLE client...");
    pClient = BLEDevice::createClient();
    pClient->setClientCallbacks(new MyClientCallback());

    if (!pClient->connect(myDevice))
    {
        Serial.println("[CONNECT] FAILED: could not connect to device");
        return false;
    }
    Serial.println("[CONNECT] Connected! Getting service...");

    BLERemoteService *pRemoteService = pClient->getService(targetServiceUUID);
    if (pRemoteService == nullptr)
    {
        Serial.println("[CONNECT] FAILED: service not found");
        pClient->disconnect();
        return false;
    }
    Serial.println("[CONNECT] Service found! Getting characteristic...");

    pRemoteCharacteristic = pRemoteService->getCharacteristic(targetCharUUID);
    if (pRemoteCharacteristic == nullptr)
    {
        Serial.println("[CONNECT] FAILED: characteristic not found");
        pClient->disconnect();
        return false;
    }
    Serial.println("[CONNECT] Characteristic found! Registering notify...");

    if (pRemoteCharacteristic->canNotify())
    {
        pRemoteCharacteristic->registerForNotify(notifyCallback);
        Serial.println("[CONNECT] Notify registered OK");
    }
    else
    {
        Serial.println("[CONNECT] WARNING: characteristic does not support notify");
    }
    connected = true;
    commandReady = true;
    vLinkerBuffer = "";
    delay(200); // даём соединению стабилизироваться перед инициализацией
    Serial.println("[CONNECT] >>> SUCCESS! <<<");
    return true;
}

bool processConnectAttempts()
{
    if (!connectInProgress)
        return false;

    if (connectPauseStart > 0)
    {
        if (millis() - connectPauseStart < BLE_CONNECT_PAUSE_MS)
            return true;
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

    return true;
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
    Serial.printf("[TX '%s'] ready=%d raw='%s'\n", cmd.c_str(), vLinkerRxLog.c_str());
    return commandReady;
}

bool initVLinkerAdapter()
{
    if (!connected || pRemoteCharacteristic == nullptr)
    {
        Serial.println("[INIT] FAILED: not connected or no characteristic");
        return false;
    }
    Serial.println("\n[INIT] === Конфигурация vLinker под блок DME (0x12) ===");

    // НЕ отправляем "AT Z" (полный ресет) по BLE: на адаптерах vLinker/ELM327
    // это сбрасывает BLE-модуль и разрывает соединение, после чего все последующие
    // AT-команды мгновенно проваливаются и инициализация срывается в WAIT_RESCAN.
    commandReady = false;

    // ===== DIAG: лямбда для логирования AT-команд =====
    auto atLog = [](const String &c)
    {
        bool ok = sendCommandAndWait(c);
        Serial.printf("[AT] %-18s -> ok=%d resp='%s'\n",
                      c.c_str(), (int)ok, vLinkerRxLog.c_str());
        return ok;
    };
    // ==================================================

    atLog("AT E0");
    sendCommandAndWait("AT H0"); // Отключаем заголовки CAN CAN-ID (612F1)

    // ИСПРАВЛЕНО: Включаем автоформатирование ISO-TP, чтобы vLinker САМ убирал "0:" и "1:"
    // и выдавал ESP32 одну склеенную строку полезной нагрузки UDS!
    atLog("AT CAF1");

    atLog("AT S0"); // Пробелы выкл
    atLog("AT L0"); // Переводы строк внутри ответа выкл
    atLog("AT AT 1");
    atLog("AT ST 64");

    atLog("AT PB C1 01");
    atLog("AT SP B");
    atLog("AT BI");
    atLog("AT CM 600");
    atLog("AT CRA 612");
    atLog("AT SH 6F1");
    atLog("AT CEA 12");

    atLog("AT FC SH 6F1");
    atLog("AT FC SD 12300F02");
    atLog("AT FC SM 1");

    if (atLog("1003") && vLinkerRxLog.indexOf("5003") != -1)
    {
        Serial.println("[INIT] >>> СЕССИЯ 10 03 АКТИВИРОВАНА НА МОТОРЕ! <<<");
        return true;
    }
    Serial.println("[INIT] FAILED: сессия 10 03 не активирована (двигатель выключен?)");
    return false;
}
