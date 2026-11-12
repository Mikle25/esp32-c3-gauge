#include "hal/log.h"
#include "ble/ble_transport.h"
#include "config/ble_config.h"
#include "config/timing_config.h"


volatile bool doConnect = false;
volatile bool connected = false;

static BLEAdvertisedDevice *myDevice = nullptr;
static BLERemoteCharacteristic *pRemoteCharacteristic = nullptr; // notify (RX)
static BLERemoteCharacteristic *pWriteCharacteristic = nullptr;  // write (TX)
static BLEClient *pClient = nullptr;

static BleLineHandler lineHandler = nullptr;
void bleSetLineHandler(BleLineHandler handler) { lineHandler = handler; }

// ============================================================
//  RX: кольцевой буфер (BLE-задача -> loop)
// ============================================================
static constexpr size_t RX_BUF_SIZE = 1024;
static uint8_t rxBuf[RX_BUF_SIZE];
static size_t rxHead = 0; // пишет BLE-задача
static size_t rxTail = 0; // читает loop
static portMUX_TYPE rxMux = portMUX_INITIALIZER_UNLOCKED;
static volatile uint16_t rxOverflows = 0;

static void rxPush(const uint8_t *data, size_t len)
{
    portENTER_CRITICAL(&rxMux);
    for (size_t i = 0; i < len; i++)
    {
        size_t next = (rxHead + 1) % RX_BUF_SIZE;
        if (next == rxTail)
        {
            rxOverflows++;
            break;
        }
        rxBuf[rxHead] = data[i];
        rxHead = next;
    }
    portEXIT_CRITICAL(&rxMux);
}

static size_t rxPop(uint8_t *out, size_t maxLen)
{
    size_t n = 0;
    portENTER_CRITICAL(&rxMux);
    while (n < maxLen && rxTail != rxHead)
    {
        out[n++] = rxBuf[rxTail];
        rxTail = (rxTail + 1) % RX_BUF_SIZE;
    }
    portEXIT_CRITICAL(&rxMux);
    return n;
}

static void rxClear()
{
    portENTER_CRITICAL(&rxMux);
    rxTail = rxHead;
    portEXIT_CRITICAL(&rxMux);
}

// ============================================================
//  RX: сборка строк (только в потоке loop)
// ============================================================
static constexpr size_t RX_LINE_MAX = 512;
static char lineBuf[RX_LINE_MAX];
static size_t lineLen = 0;
static bool responseReady = false;
static unsigned long lastTxMs = 0;
static String responseLog;

static bool isHex(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f');
}

static void onPrompt()
{
    if (lineLen > 0)
    {
        lineBuf[lineLen] = '\0';
        String line(lineBuf);
        lineLen = 0;
        if (responseLog.length() < 512)
            responseLog += line + "\n";
        LOGI("RX", "'%s' (+%lu ms)", line.c_str(), millis() - lastTxMs);
        if (lineHandler)
            lineHandler(line);
    }
    else
    {
        LOGD("RX", "prompt only, no data (+%lu ms)", millis() - lastTxMs);
    }
    responseReady = true;
}

// Многокадровый ответ ELM: "00B" (длина) "0:5902.." "1:.." ... "A:.."
// Префикс кадра "N:" убираем; перед "0:" стоит заголовок длины (3 hex) — его тоже.
static void onFrameMarker()
{
    if (lineLen == 0)
        return;
    char idx = lineBuf[--lineLen];
    if (!isHex(idx))
        return;
    if (idx == '0' && lineLen == 3 && isHex(lineBuf[0]) && isHex(lineBuf[1]) && isHex(lineBuf[2]))
        lineLen = 0; // заголовок длины
}

static void feedChar(char c)
{
    switch (c)
    {
    case '>':
        onPrompt();
        break;
    case '\r':
    case '\n':
    case ' ':
        break;
    case ':':
        onFrameMarker();
        break;
    default:
        if (lineLen < RX_LINE_MAX - 1)
            lineBuf[lineLen++] = c;
        break;
    }
}

void blePoll()
{
    uint8_t chunk[64];
    size_t n;
    while ((n = rxPop(chunk, sizeof(chunk))) > 0)
    {
        LOGT("RAW", "%u bytes", (unsigned)n);
        for (size_t i = 0; i < n; i++)
            feedChar((char)chunk[i]);
    }

    if (rxOverflows)
    {
        LOGW("BLE", "RX overflow x%u", (unsigned)rxOverflows);
        rxOverflows = 0;
    }
}

bool bleResponseReady() { return responseReady; }
const String &bleResponseLog() { return responseLog; }

// Колбэк BLE-задачи: только копирование байтов
static void notifyCallback(BLERemoteCharacteristic *, uint8_t *pData, size_t length, bool)
{
    rxPush(pData, length);
}

// ============================================================
//  TX
// ============================================================
bool bleSendLine(const String &cmd)
{
    if (!connected || pWriteCharacteristic == nullptr)
        return false;
    responseReady = false;
    responseLog = "";
    lastTxMs = millis();
    LOGI("TX", "'%s'", cmd.c_str());
    String payload = cmd + "\r";
    bool withResponse = !pWriteCharacteristic->canWriteNoResponse();
    pWriteCharacteristic->writeValue((uint8_t *)payload.c_str(), payload.length(), withResponse);
    return true;
}

// ============================================================
//  Колбэки BLE (выполняются в BLE-задаче: только флаги!)
// ============================================================
class ClientCallback : public BLEClientCallbacks
{
    void onConnect(BLEClient *) {}
    void onDisconnect(BLEClient *)
    {
        connected = false;
        doConnect = false;
        LOGI("BLE", "device disconnected");
    }
};
static ClientCallback clientCallback;

static bool isObdAdapter(BLEAdvertisedDevice &adv)
{
    if (adv.haveServiceUUID())
    {
        for (const char *u : BLE_KNOWN_ADV_UUIDS)
            if (adv.isAdvertisingService(BLEUUID(u)))
                return true;
    }
    if (adv.haveName())
    {
        String name = String(adv.getName().c_str());
        name.toLowerCase();
        for (const char *h : BLE_NAME_HINTS)
            if (name.indexOf(h) >= 0)
                return true;
    }
    return false;
}

class AdvertisedDeviceCallbacks : public BLEAdvertisedDeviceCallbacks
{
    void onResult(BLEAdvertisedDevice adv)
    {
        if (doConnect)
            return; // уже нашли
        if (isObdAdapter(adv))
        {
            BLEDevice::getScan()->stop();
            if (myDevice != nullptr)
                delete myDevice;
            myDevice = new BLEAdvertisedDevice(adv);
            doConnect = true; // флаг ставим последним
            LOGI("BLE_SCAN", "OBD adapter found: %s, RSSI=%d", adv.getName().c_str(), adv.getRSSI());
        }
    }
};

// ============================================================
//  Сканирование
// ============================================================
void initBLEScanner()
{
    BLEDevice::init("");
    BLEDevice::setPower(ESP_PWR_LVL_N3);
    BLEScan *pBLEScan = BLEDevice::getScan();
    pBLEScan->setAdvertisedDeviceCallbacks(new AdvertisedDeviceCallbacks());
    pBLEScan->setInterval(1349);
    pBLEScan->setWindow(449);
    pBLEScan->setActiveScan(true);
}

static unsigned long scanStartTime = 0;
static bool scanActive = false;
static volatile bool scanComplete = false;

static void onScanComplete(BLEScanResults) { scanComplete = true; }

void restartScan()
{
    if (scanActive)
    {
        BLEDevice::getScan()->stop();
        scanActive = false;
    }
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
    pWriteCharacteristic = nullptr;
    connected = false;
    doConnect = false;
    rxClear();
    lineLen = 0;

    scanComplete = false;
    BLEDevice::getScan()->start(SCAN_TIME_SECONDS, onScanComplete, false);
    scanStartTime = millis();
    scanActive = true;
    LOGI("BLE", "scanning...");
}

bool isScanComplete()
{
    if (!scanActive)
        return true;
    if (doConnect || scanComplete)
    {
        scanActive = false;
        return true;
    }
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
//  Подключение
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
    pRemoteCharacteristic = nullptr;
    pWriteCharacteristic = nullptr;

    LOGI("CONNECT", "Creating BLE client...");
    pClient = BLEDevice::createClient();
    pClient->setClientCallbacks(&clientCallback);

    if (!pClient->connect(myDevice))
    {
        LOGE("CONNECT", "FAILED: could not connect to device");
        return false;
    }
    LOGI("CONNECT", "Connected! Getting service...");

    pWriteCharacteristic = nullptr;
    pRemoteCharacteristic = nullptr;

    // Динамическое определение: ищем характеристики notify + write в любом сервисе
    {
        LOGI("CONNECT", "Discovering characteristics...");
        BLERemoteCharacteristic *notifyC = nullptr, *writeC = nullptr, *bothC = nullptr;
        auto *services = pClient->getServices();
        if (services != nullptr)
        {
            for (auto &sv : *services)
            {
                String id = String(sv.first.c_str());
                id.toLowerCase();
                // пропускаем стандартные GAP/GATT/DeviceInfo
                if (id.startsWith("00001800") || id.startsWith("00001801") || id.startsWith("0000180a"))
                    continue;
                auto *chars = sv.second->getCharacteristics();
                if (chars == nullptr)
                    continue;
                for (auto &ch : *chars)
                {
                    BLERemoteCharacteristic *c = ch.second;
                    bool w = c->canWrite() || c->canWriteNoResponse();
                    bool n = c->canNotify();
                    if (w && n && bothC == nullptr)
                        bothC = c;
                    else if (n && notifyC == nullptr)
                        notifyC = c;
                    else if (w && writeC == nullptr)
                        writeC = c;
                }
                if (bothC || (notifyC && writeC))
                    break; // нашли в этом сервисе
            }
        }
        if (bothC)
            pRemoteCharacteristic = pWriteCharacteristic = bothC;
        else if (notifyC && writeC)
        {
            pRemoteCharacteristic = notifyC;
            pWriteCharacteristic = writeC;
        }
    }

    if (pRemoteCharacteristic == nullptr || pWriteCharacteristic == nullptr)
    {
        LOGE("CONNECT", "FAILED: no suitable characteristics");
        pRemoteCharacteristic = pWriteCharacteristic = nullptr;
        pClient->disconnect();
        return false;
    }
    LOGI("CONNECT", "RX char=%s TX char=%s", pRemoteCharacteristic->getUUID().toString().c_str(),
         pWriteCharacteristic->getUUID().toString().c_str());

    if (pRemoteCharacteristic->canNotify())
    {
        pRemoteCharacteristic->registerForNotify(notifyCallback);
        LOGI("CONNECT", "Notify registered OK");
    }
    else
    {
        LOGW("CONNECT", "WARNING: characteristic does not support notify");
    }

    rxClear();
    lineLen = 0;
    responseReady = true;
    responseLog = "";
    connected = true;
    LOGI("CONNECT", "SUCCESS!");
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

bool getConnectResult() { return connectResult; }

void bleDisconnect()
{
    if (pClient != nullptr)
        pClient->disconnect();
    connected = false;
}
