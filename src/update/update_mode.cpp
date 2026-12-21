#include "update/update_mode.h"
#include <Arduino.h>
#include <HTTPClient.h>
#include <HTTPUpdate.h>
#include <LittleFS.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_ota_ops.h>
#include <string.h>
#include "app/input_handler.h"
#include "ble/ble_transport.h"
#include "config/timing_config.h"
#include "config/update_config.h"
#include "data/profiles.h"
#include "gauge_core/manifest.h"
#include "hal/log.h"
#include "obd/dtc_text.h"
#include "trip/trip_log.h"
#include "ui/display.h"
#include "update/cloud_certs.h"
#include "update/github_certs.h"
#include "update/wifi_store.h"

#ifndef FW_VERSION
#define FW_VERSION ""
#endif

static const char *installedVersion() { return FW_VERSION[0] ? FW_VERSION : "dev"; }

// Ждёт нажатия; список перерисовывается, чтобы мигал курсор. Долго никто не жмёт — выходим.
static ButtonEvent waitButton(const char *title, const char *const *items, uint8_t count, uint8_t cursor)
{
  unsigned long start = millis();
  unsigned long lastDraw = 0;
  clearPendingButtons(); // нажатие во время подключения не должно сразу закрыть список или ошибку
  for (;;)
  {
    unsigned long now = millis();
    ButtonEvent e = pollButtons(now);
    if (e != BUTTON_NONE)
      return e;
    if (now - start >= UPDATE_IDLE_MS)
      ESP.restart();
    if (items && now - lastDraw >= DISPLAY_FRAME_MS)
    {
      lastDraw = now;
      getDisplay().showList(title, items, count, cursor);
    }
    delay(5);
  }
}

// Те же жесты, что в главном меню: К2 вниз, К1 вверх, удержание К1 — выбрать, удержание К2 — назад (возвращает -1)
static int choose(const char *title, const char *const *items, uint8_t count)
{
  uint8_t cursor = 0;
  for (;;)
  {
    ButtonEvent e = waitButton(title, items, count, cursor);
    if (e == BUTTON_PAGE_LONG)
      return -1;
    if (e == BUTTON_MENU_LONG)
      return cursor;
    if (e == BUTTON_PAGE)
      cursor = (cursor + 1) % count;
    else if (e == BUTTON_MENU_SHORT)
      cursor = (cursor + count - 1) % count;
  }
}

// Показать причину, дождаться любой кнопки и перезагрузиться (прошивка не менялась)
static void fail(const char *text)
{
  LOGE("UPDATE", "%s", text);
  showDisplayMessage(text);
  waitButton(nullptr, nullptr, 0, 0);
  ESP.restart();
}

struct Network
{
  char ssid[33];
  int8_t rssi;
  int8_t slot; // слот с сохранённым паролем, -1 — пароля нет
};

static int8_t savedSlot(const char *name)
{
  String ssid, pass;
  for (uint8_t i = 0; i < WIFI_SLOTS; i++)
    if (wifiLoad(i, ssid, pass) && ssid == name)
      return i;
  return -1;
}

// Видимые сети без повторов: сначала с сохранённым паролем, дальше по силе сигнала
static uint8_t scanWifi(Network *out, uint8_t max)
{
  WiFi.mode(WIFI_STA);
  int found = WiFi.scanNetworks(); // результат уже отсортирован по сигналу
  LOGI("WIFI", "scan: %d networks", found);
  uint8_t n = 0;
  for (uint8_t pass = 0; pass < 2; pass++)
    for (int i = 0; i < found && n < max; i++)
    {
      String name = WiFi.SSID(i);
      int8_t slot = savedSlot(name.c_str());
      if (name.length() == 0 || name.length() >= sizeof(out[0].ssid) || (slot >= 0) != (pass == 0))
        continue;
      bool dup = false;
      for (uint8_t k = 0; k < n; k++)
        dup = dup || name == out[k].ssid;
      if (dup)
        continue;
      strcpy(out[n].ssid, name.c_str());
      out[n].rssi = (int8_t)WiFi.RSSI(i);
      out[n].slot = slot;
      n++;
    }
  WiFi.scanDelete();
  return n;
}

static bool connectSaved(uint8_t slot)
{
  String ssid, pass;
  if (!wifiLoad(slot, ssid, pass))
    return false;
  WiFi.disconnect();
  WiFi.begin(ssid.c_str(), pass.c_str());
  WiFi.setTxPower(UPDATE_WIFI_TX_POWER);
  unsigned long start = millis();
  while (millis() - start < UPDATE_WIFI_WAIT_MS)
  {
    if (WiFi.status() == WL_CONNECTED)
      return true;
    delay(100);
  }
  LOGW("WIFI", "no connection, status=%d", (int)WiFi.status());
  return false;
}

// Список найденных сетей; возвращается после успешного подключения. "*" — пароль сохранён.
static void pickWifi()
{
  static Network nets[UPDATE_MAX_NETWORKS];
  static char labels[UPDATE_MAX_NETWORKS][21];
  const char *items[UPDATE_MAX_NETWORKS + 2];
  for (;;)
  {
    showDisplayMessage("SCANNING WIFI...");
    uint8_t n = scanWifi(nets, UPDATE_MAX_NETWORKS);
    for (uint8_t i = 0; i < n; i++)
    {
      snprintf(labels[i], sizeof(labels[i]), "%s%.18s", nets[i].slot >= 0 ? "*" : " ", nets[i].ssid);
      items[i] = labels[i];
    }
    items[n] = "RESCAN";
    items[n + 1] = "BACK";

    int pick = choose("SELECT WIFI", items, n + 2);
    if (pick < 0 || pick == n + 1)
      ESP.restart();
    if (pick == n)
      continue;
    if (nets[pick].slot < 0)
    {
      showDisplayMessage("NO PASSWORD (USB)");
      delay(2000);
      continue;
    }
    showDisplayMessage("CONNECTING WIFI...");
    if (connectSaved((uint8_t)nets[pick].slot))
      return;
    showDisplayMessage("WIFI FAILED");
    delay(2000);
  }
}

// Редиректы GitHub ведут на другой сервер, а HTTPClient из Arduino core 2.x может переиспользовать
// старое соединение. Поэтому идём по ним сами, каждый раз с новым клиентом.
// Возвращает конечный URL (пусто — ошибка); если body != nullptr, читает туда тело ответа.
static String resolveUrl(String url, String *body)
{
  for (uint8_t hop = 0; hop < 4; hop++)
  {
    WiFiClientSecure client;
    client.setCACert(GITHUB_ROOT_CAS);
    HTTPClient http;
    const char *headers[] = {"Location"};
    if (!http.begin(client, url))
      return String();
    http.collectHeaders(headers, 1);
    int code = http.GET();
    LOGI("UPDATE", "GET hop %u -> %d", hop, code);
    if (code == HTTP_CODE_MOVED_PERMANENTLY || code == HTTP_CODE_FOUND || code == HTTP_CODE_TEMPORARY_REDIRECT)
    {
      url = http.header("Location");
      if (!url.startsWith("https://"))
        return String();
      continue;
    }
    if (code != HTTP_CODE_OK)
      return String();
    if (body)
    {
      int size = http.getSize();
      if (size <= 0 || size > (int)UPDATE_MANIFEST_MAX)
        return String();
      *body = http.getString();
    }
    return url;
  }
  return String();
}

// Проверка связи с админкой: один GET без редиректов, ответ в консоль
static void probeCloud(const char *url)
{
  WiFiClientSecure client;
  client.setCACert(CLOUD_ROOT_CAS);
  HTTPClient http;
  if (!http.begin(client, url))
  {
    Serial.println("cloud: bad url");
    return;
  }
  int code = http.GET();
  Serial.printf("cloud: %d, heap=%u\n", code, (unsigned)ESP.getFreeHeap());
  if (code == HTTP_CODE_OK && http.getSize() <= (int)UPDATE_MANIFEST_MAX)
    Serial.println(http.getString());
  http.end();
}

void runWifiTest(const char *cloudUrl)
{
  setCpuFrequencyMhz(CPU_UPDATE_MHZ);
  tripEnd("wifi test"); // дальше перезагрузка: сбросить буфер журнала
  bleRelease();
  static Network nets[UPDATE_MAX_NETWORKS];
  uint8_t n = scanWifi(nets, UPDATE_MAX_NETWORKS);
  for (uint8_t i = 0; i < n; i++)
    Serial.printf("%c %-32s %d dBm\n", nets[i].slot >= 0 ? '*' : ' ', nets[i].ssid, nets[i].rssi);
  for (uint8_t i = 0; i < n; i++)
  {
    if (nets[i].slot < 0)
      continue;
    Serial.printf("connecting to %s... ", nets[i].ssid);
    if (!connectSaved((uint8_t)nets[i].slot))
    {
      Serial.println("FAILED");
      continue;
    }
    Serial.println(WiFi.localIP());
    if (cloudUrl)
    {
      probeCloud(cloudUrl);
      continue;
    }
    String manifest;
    bool ok = resolveUrl(String(RELEASES_URL) + "/latest/download/manifest.txt", &manifest).length() > 0;
    Serial.printf("manifest: %s\n%s", ok ? "OK" : "FAILED", manifest.c_str());
  }
  Serial.println("wifi test done, rebooting");
  delay(500);
  ESP.restart();
}

// Скачивает настройки из админки и сохраняет. Возвращает строку для экрана.
// Словарь ошибок мотора: не обязателен, при любой неудаче остаётся прежний
static const char *syncFaults(const String &key)
{
  WiFiClientSecure client;
  client.setCACert(CLOUD_ROOT_CAS);
  HTTPClient http;
  if (!http.begin(client, String(ADMIN_URL) + "/api/device/dtc"))
    return ", NO FAULT LIST";
  http.addHeader("Authorization", "Bearer " + key);
  const int code = http.GET();
  LOGI("SYNC", "dtc -> %d", code);
  const int size = http.getSize();
  if (code == HTTP_CODE_NOT_FOUND)
    return "";
  if (code != HTTP_CODE_OK || size == 0 || size > (int)DTC_MAX_BYTES) // size -1: сервер длину не сообщил
    return ", NO FAULT LIST";
  // shortcut: словарь того же размера считаем прежним, чтобы не переписывать флеш; иначе нужен хэш
  File current = LittleFS.exists(DTC_FILE) ? LittleFS.open(DTC_FILE, FILE_READ) : File();
  if (current && (int)current.size() == size)
    return "";
  current.close();
  File file = LittleFS.open(DTC_TEMP_FILE, FILE_WRITE);
  const int length = file ? http.writeToStream(&file) : -1; // обрыв даёт отрицательный код
  const bool written = length > 0 && length <= (int)DTC_MAX_BYTES && (size < 0 || length == size);
  file.close();
  http.end();
  if (written && LittleFS.rename(DTC_TEMP_FILE, DTC_FILE))
    return "";
  LittleFS.remove(DTC_TEMP_FILE);
  return ", NO FAULT LIST";
}

static String syncSettings(const String &key)
{
  WiFiClientSecure client;
  client.setCACert(CLOUD_ROOT_CAS);
  HTTPClient http;
  if (!http.begin(client, String(ADMIN_URL) + "/api/device/settings"))
    return "SYNC FAILED";
  http.addHeader("Authorization", "Bearer " + key);
  int code = http.GET();
  LOGI("SYNC", "GET -> %d", code);
  if (code == HTTP_CODE_UNAUTHORIZED)
    return "BAD DEVICE KEY";
  if (code == HTTP_CODE_NOT_FOUND)
    return "NOTHING PUBLISHED";
  if (code != HTTP_CODE_OK)
    return "SERVER ERROR " + String(code);
  if (http.getSize() > (int)SETTINGS_MAX_BYTES)
    return "SETTINGS TOO BIG";
  String body = http.getString(); // обрезанный ответ не пройдёт разбор JSON
  http.end();
  client.stop(); // освободить память TLS до второго соединения (словарь ошибок)

  uint32_t revision = 0;
  switch (saveSettings(body.c_str(), body.length(), &revision))
  {
  case SAVE_OK:        return "SAVED REVISION " + String(revision) + syncFaults(key);
  case SAVE_UNCHANGED: return "UP TO DATE, REV " + String(revision) + syncFaults(key);
  case SAVE_REJECTED:  return "BAD SETTINGS";
  default:             return "SAVE FAILED";
  }
}

// Общий вход в режим с Wi-Fi: выход только перезагрузкой
static void enterWifiMode(const char *reason)
{
  // выход отсюда — перезагрузка: иначе только что обновлённую прошивку откатит загрузчик
  esp_ota_mark_app_valid_cancel_rollback();
  tripEnd(reason); // и сбросить буфер журнала
  setCpuFrequencyMhz(CPU_UPDATE_MHZ);
  bleRelease(); // TLS нужна память BLE
}

void runSyncMode()
{
  LOGI("SYNC", "enter");
  enterWifiMode("sync");
  const String key = deviceKey();
  if (key.length() == 0)
    fail("NO DEVICE KEY (USB)");
  pickWifi();
  showDisplayMessage("SYNCING...");
  const String result = syncSettings(key);
  LOGI("SYNC", "%s", result.c_str());
  showDisplayMessage(result.c_str());
  delay(SYNC_RESULT_MS);
  ESP.restart();
}

static const String REJECTED_LOG = "REJECTED";

// Один файл журнала на сервер. nullptr — принят и удалён, иначе причина (файл остаётся).
static String uploadLog(const String &key, uint32_t id)
{
  char path[32];
  tripCsvPath(path, sizeof(path), id);
  File file = LittleFS.open(path, FILE_READ);
  if (!file)
    return "FILE ERROR";
  WiFiClientSecure client;
  client.setCACert(CLOUD_ROOT_CAS);
  HTTPClient http;
  http.setTimeout(LOG_UPLOAD_TIMEOUT_MS); // сервер ещё передаёт строки в таблицу
  if (!http.begin(client, String(ADMIN_URL) + "/api/device/log?trip=" + id))
    return "SEND FAILED";
  http.addHeader("Authorization", "Bearer " + key);
  http.addHeader("Content-Type", "text/csv");
  const int code = http.sendRequest("POST", &file, file.size());
  const String answer = code == HTTP_CODE_OK ? http.getString() : String();
  http.end();
  file.close();
  LOGI("LOGS", "trip %lu -> %d", (unsigned long)id, code);
  if (code == HTTP_CODE_OK && answer.indexOf("\"ok\":true") >= 0)
  {
    tripRemove(id); // только после явного «принято» от сервера
    return String();
  }
  if (code == HTTP_CODE_UNAUTHORIZED)
    return "BAD DEVICE KEY";
  if (code == HTTP_CODE_UNPROCESSABLE_ENTITY)
    return REJECTED_LOG; // файл сервер не примет никогда
  return "SERVER ERROR " + String(code);
}

static String sendLogs(const String &key)
{
  static uint32_t ids[LOG_UPLOAD_MAX_FILES];
  const size_t n = tripFinishedIds(ids, LOG_UPLOAD_MAX_FILES);
  if (n == 0)
    return "NO LOGS";
  size_t sent = 0, rejected = 0;
  for (size_t i = 0; i < n; i++)
  {
    showDisplayMessage(("SENDING " + String(i + 1) + "/" + String(n)).c_str());
    const String error = uploadLog(key, ids[i]);
    if (error.length() == 0)
      sent++;
    else if (error == REJECTED_LOG)
      rejected++; // остаётся на приборе, но не мешает остальным
    else
      return error + " (" + String(sent) + "/" + String(n) + " SENT)";
  }
  return "SENT " + String(sent) + (rejected ? ", REJECTED " + String(rejected) : String());
}

void runSendLogsMode()
{
  LOGI("LOGS", "enter");
  enterWifiMode("send logs");
  const String key = deviceKey();
  if (key.length() == 0)
    fail("NO DEVICE KEY (USB)");
  pickWifi();
  showDisplayMessage("SENDING...");
  const String result = sendLogs(key);
  LOGI("LOGS", "%s", result.c_str());
  showDisplayMessage(result.c_str());
  delay(SYNC_RESULT_MS);
  ESP.restart();
}

// Команды "sync" и "sendlogs": подключиться к первой видимой сохранённой сети, сделать дело, перезагрузиться
static void runViaSavedWifi(const char *reason, String (*job)(const String &))
{
  const String key = deviceKey();
  if (key.length() == 0)
  {
    Serial.println("no device key, use: devkey <key>");
    return;
  }
  enterWifiMode(reason);
  static Network nets[UPDATE_MAX_NETWORKS];
  uint8_t n = scanWifi(nets, UPDATE_MAX_NETWORKS);
  String result = "NO WIFI";
  for (uint8_t i = 0; i < n; i++)
    if (nets[i].slot >= 0 && connectSaved((uint8_t)nets[i].slot))
    {
      result = job(key);
      break;
    }
  Serial.printf("%s: %s\nrebooting\n", reason, result.c_str());
  delay(500);
  ESP.restart();
}

void runSyncTest() { runViaSavedWifi("sync", syncSettings); }
void runSendLogsTest() { runViaSavedWifi("sendlogs", sendLogs); }

static void install(const char *version)
{
  showDisplayMessage("PREPARING...");
  String url = resolveUrl(String(RELEASES_URL) + "/download/v" + version + "/firmware.bin", nullptr);
  if (url.length() == 0)
    fail("DOWNLOAD FAILED");

  WiFiClientSecure client;
  client.setCACert(GITHUB_ROOT_CAS);
  httpUpdate.rebootOnUpdate(false);
  httpUpdate.onProgress([](int done, int total) {
    static uint8_t shown = 0xFF;
    uint8_t percent = total > 0 ? (uint8_t)((int64_t)done * 100 / total) : 0;
    if (percent != shown)
    {
      shown = percent;
      getDisplay().showProgress("DOWNLOADING", percent);
    }
  });
  // Раздел загрузки переключается только после проверки образа: обрыв оставляет старую прошивку
  if (httpUpdate.update(client, url) != HTTP_UPDATE_OK)
  {
    LOGE("UPDATE", "%s", httpUpdate.getLastErrorString().c_str());
    fail("UPDATE FAILED");
  }
  showDisplayMessage("DONE. REBOOTING...");
  delay(1500);
  ESP.restart();
}

void runUpdateMode()
{
  LOGI("UPDATE", "enter, installed %s", installedVersion());
  enterWifiMode("update");

  pickWifi();

  showDisplayMessage("LOADING VERSIONS...");
  String manifest;
  if (resolveUrl(String(RELEASES_URL) + "/latest/download/manifest.txt", &manifest).length() == 0)
    fail("NO MANIFEST");

  static char versions[UPDATE_MAX_VERSIONS][gc::VERSION_LEN];
  uint8_t n = (uint8_t)gc::parseManifest(manifest.c_str(), versions, UPDATE_MAX_VERSIONS);
  if (n == 0)
    fail("NO VERSIONS");

  static char labels[UPDATE_MAX_VERSIONS][gc::VERSION_LEN + 2];
  const char *items[UPDATE_MAX_VERSIONS + 1];
  for (uint8_t i = 0; i < n; i++)
  {
    snprintf(labels[i], sizeof(labels[i]), "%s%s", versions[i],
             strcmp(versions[i], installedVersion()) == 0 ? " *" : "");
    items[i] = labels[i];
  }
  items[n] = "BACK";

  char title[24];
  snprintf(title, sizeof(title), "UPDATE  now %s", installedVersion());
  for (;;)
  {
    int pick = choose(title, items, n + 1);
    if (pick < 0 || pick == n)
      ESP.restart();

    char question[24];
    snprintf(question, sizeof(question), "INSTALL %s?", versions[pick]);
    const char *const answers[] = {"NO", "YES"};
    if (choose(question, answers, 2) == 1)
      install(versions[pick]);
  }
}
