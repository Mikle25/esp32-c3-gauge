#include "hal/log.h"
#include "ble/ble_transport.h"
#include "config/ble_config.h"
#include "config/timing_config.h"
#include "gauge_core/elm_line.h"


volatile bool doConnect = false;
volatile bool connected = false;

static NimBLEAddress myDevice; // адрес найденного адаптера
static NimBLERemoteCharacteristic *pRemoteCharacteristic = nullptr; // notify (RX)
static NimBLERemoteCharacteristic *pWriteCharacteristic = nullptr;  // write (TX)
static NimBLEClient *pClient = nullptr;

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
//  RX: сборка строк (только в потоке loop; сам разбор — gauge_core/elm_line)
// ============================================================
static gc::ElmLineAssembler assembler;
static bool responseReady = false;
static unsigned long lastTxMs = 0;
static char responseLog[512]; // все строки ответа после последней команды (для init адаптера)
static size_t responseLogLen = 0;

static void responseLogClear()
{
    responseLog[0] = '\0';
    responseLogLen = 0;
}

static void responseLogAppend(const char *line)
{
    size_t n = strlen(line);
    if (responseLogLen + n + 2 > sizeof(responseLog))
        return;
    memcpy(responseLog + responseLogLen, line, n);
    responseLogLen += n;
    responseLog[responseLogLen++] = '\n';
    responseLog[responseLogLen] = '\0';
}

static void onPrompt()
{
    if (assembler.length() > 0)
    {
        const char *line = assembler.line();
        responseLogAppend(line);
        LOGI("RX", "'%s' (+%lu ms)", line, millis() - lastTxMs);
        if (lineHandler)
            lineHandler(line);
    }
    else
    {
        LOGD("RX", "prompt only, no data (+%lu ms)", millis() - lastTxMs);
    }
    responseReady = true;
}

void blePoll()
{
    uint8_t chunk[64];
    size_t n;
    while ((n = rxPop(chunk, sizeof(chunk))) > 0)
    {
        LOGT("RAW", "%u bytes", (unsigned)n);
        for (size_t i = 0; i < n; i++)
            if (assembler.feed((char)chunk[i]))
                onPrompt();
    }

    if (rxOverflows)
    {
        LOGW("BLE", "RX overflow x%u", (unsigned)rxOverflows);
        rxOverflows = 0;
    }
}

bool bleResponseReady() { return responseReady; }
const char *bleResponseLog() { return responseLog; }

// Колбэк BLE-задачи: только копирование байтов
static void notifyCallback(NimBLERemoteCharacteristic *, uint8_t *pData, size_t length, bool)
{
    rxPush(pData, length);
}

// ============================================================
//  TX
// ============================================================
bool bleSendLine(const char *cmd)
{
    if (!connected || pWriteCharacteristic == nullptr)
        return false;
    char payload[48];
    int n = snprintf(payload, sizeof(payload), "%s\r", cmd);
    if (n < 0 || (size_t)n >= sizeof(payload))
    {
        LOGE("TX", "command too long (%d)", n);
        return false;
    }
    responseReady = false;
    responseLogClear();
    lastTxMs = millis();
    LOGI("TX", "'%s'", cmd);
    bool withResponse = !pWriteCharacteristic->canWriteNoResponse();
    pWriteCharacteristic->writeValue((const uint8_t *)payload, (size_t)n, withResponse);
    return true;
}

// ============================================================
//  Колбэки BLE (выполняются в BLE-задаче: только флаги!)
// ============================================================
class ClientCallback : public NimBLEClientCallbacks
{
    void onDisconnect(NimBLEClient *, int reason) override
    {
        connected = false;
        doConnect = false;
        LOGI("BLE", "device disconnected, reason=%d", reason);
    }
};
static ClientCallback clientCallback;

static bool isObdAdapter(const NimBLEAdvertisedDevice &adv)
{
    if (adv.haveServiceUUID())
    {
        for (const char *u : BLE_KNOWN_ADV_UUIDS)
            if (adv.isAdvertisingService(NimBLEUUID(u)))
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

static bool scanActive = false;
static volatile bool scanComplete = false;

class ScanCallbacks : public NimBLEScanCallbacks
{
    void onResult(const NimBLEAdvertisedDevice *adv) override
    {
        if (doConnect)
            return; // уже нашли
        if (isObdAdapter(*adv))
        {
            myDevice = adv->getAddress();
            doConnect = true; // флаг ставим последним
            LOGI("BLE_SCAN", "OBD adapter found: %s, RSSI=%d", adv->getName().c_str(), adv->getRSSI());
            NimBLEDevice::getScan()->stop();
        }
    }
    void onScanEnd(const NimBLEScanResults &, int) override { scanComplete = true; }
};
static ScanCallbacks scanCallbacks;

// ============================================================
//  Сканирование
// ============================================================
void initBLEScanner()
{
    NimBLEDevice::init("");
    NimBLEDevice::setPower(-3);
    NimBLEScan *pBLEScan = NimBLEDevice::getScan();
    pBLEScan->setScanCallbacks(&scanCallbacks);
    pBLEScan->setInterval(1349);
    pBLEScan->setWindow(449);
    pBLEScan->setActiveScan(true);
    pBLEScan->setMaxResults(0); // список не копим, хватает колбэка
}

static unsigned long scanStartTime = 0;

static void deleteClient()
{
    if (pClient != nullptr)
    {
        NimBLEDevice::deleteClient(pClient);
        pClient = nullptr;
    }
    pRemoteCharacteristic = nullptr;
    pWriteCharacteristic = nullptr;
}

void restartScan()
{
    if (scanActive)
    {
        NimBLEDevice::getScan()->stop();
        scanActive = false;
    }
    deleteClient();
    connected = false;
    doConnect = false;
    rxClear();
    assembler.reset();

    scanComplete = false;
    NimBLEDevice::getScan()->start(SCAN_TIME_SECONDS * 1000UL);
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
        NimBLEDevice::getScan()->stop();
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
    deleteClient();

    LOGI("CONNECT", "Creating BLE client...");
    pClient = NimBLEDevice::createClient();
    if (pClient == nullptr)
    {
        LOGE("CONNECT", "FAILED: no free client");
        return false;
    }
    pClient->setClientCallbacks(&clientCallback, false);

    if (!pClient->connect(myDevice))
    {
        LOGE("CONNECT", "FAILED: could not connect to device");
        return false;
    }
    LOGI("CONNECT", "Connected! Getting service...");

    // Динамическое определение: ищем характеристики notify + write в любом сервисе
    {
        LOGI("CONNECT", "Discovering characteristics...");
        NimBLERemoteCharacteristic *notifyC = nullptr, *writeC = nullptr, *bothC = nullptr;
        for (NimBLERemoteService *sv : pClient->getServices(true))
        {
            const NimBLEUUID &id = sv->getUUID();
            // пропускаем стандартные GAP/GATT/DeviceInfo
            if (id == NimBLEUUID((uint16_t)0x1800) || id == NimBLEUUID((uint16_t)0x1801) || id == NimBLEUUID((uint16_t)0x180A))
                continue;
            for (NimBLERemoteCharacteristic *c : sv->getCharacteristics(true))
            {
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
        if (pRemoteCharacteristic->subscribe(true, notifyCallback))
            LOGI("CONNECT", "Notify registered OK");
        else
            LOGW("CONNECT", "WARNING: subscribe failed");
    }
    else
    {
        LOGW("CONNECT", "WARNING: characteristic does not support notify");
    }

    rxClear();
    assembler.reset();
    responseReady = true;
    responseLogClear();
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

void bleShutdown()
{
    if (scanActive)
    {
        NimBLEDevice::getScan()->stop();
        scanActive = false;
    }
    doConnect = false;
    connectInProgress = false;
    bleDisconnect();
}

void bleRelease()
{
    bleShutdown();
    NimBLEDevice::deinit(true);
    pClient = nullptr;
    pRemoteCharacteristic = pWriteCharacteristic = nullptr;
}
