#include "app/serial_cli.h"
#include "app/fake_car.h"
#include <Arduino.h>
#include <stdio.h>
#include <string.h>
#include "app/device_state.h"
#include "ble/ble_transport.h"
#include "health/health_monitor.h"
#include "obd/engine_state.h"
#include "obd/obd_poller.h"
#include "trip/trip_log.h"
#include "update/update_mode.h"
#include "update/wifi_store.h"

static char lineBuf[112]; // "wifi1 " + имя сети (32) + "|" + пароль (63)
static size_t lineLen = 0;

static void printHelp()
{
  Serial.println("commands:");
  Serial.println("  status        link, engine, trip, heap");
  Serial.println("  stats         poll counters and watch-list values");
  Serial.println("  health        state of every health rule");
  Serial.println("  trips         list stored trips");
  Serial.println("  dump <id>     print trip samples (CSV)");
  Serial.println("  sum <id>      print trip summary (JSON)");
  Serial.println("  rmtrips       delete all finished trips");
  Serial.println("  wifi          list saved networks");
  Serial.println("  wifitest      scan, connect to saved networks, reboot");
  Serial.println("  cloudtest url GET https url via saved networks, reboot");
  Serial.println("  devkey <key>  save device key for SYNC (empty: show if set)");
  Serial.println("  sync          download settings from admin, reboot");
  Serial.println("  sendlogs      send finished records to the server, reboot");
#ifdef FAKE_CAR
  Serial.println("  fake on|off   pretend a car is connected (bench test); off reboots");
  Serial.println("  rec           start/stop recording like the RECORD menu item");
#endif
  Serial.println("  wifi1 n|pass  save network 1 (wifi2 - network 2) for UPDATE");
}

static const char *stateText()
{
  switch (deviceState)
  {
  case STATE_SCANNING:    return "SCANNING";
  case STATE_CONNECTING:  return "CONNECTING";
  case STATE_INIT:        return "INIT";
  case STATE_ACTIVE:      return "ACTIVE";
  case STATE_WAIT_RESCAN: return "WAIT_RESCAN";
  }
  return "?";
}

static void printWifi()
{
  String ssid, pass;
  for (uint8_t i = 0; i < WIFI_SLOTS; i++) // пароли не печатаем
    Serial.printf("wifi%u: %s\n", i + 1, wifiLoad(i, ssid, pass) ? ssid.c_str() : "(empty)");
}

// "<имя>|<пароль>": имя может содержать пробелы
static void saveWifi(uint8_t slot, const char *arg)
{
  const char *sep = strchr(arg, '|');
  char ssid[33];
  if (!sep || sep == arg || (size_t)(sep - arg) >= sizeof(ssid))
  {
    Serial.println("usage: wifi1 name|password");
    return;
  }
  memcpy(ssid, arg, sep - arg);
  ssid[sep - arg] = '\0';
  Serial.println(wifiSave(slot, ssid, sep + 1) ? "saved" : "save failed");
}

static void runCommand(const char *cmd)
{
  unsigned long id = 0;
  if (cmd[0] == '\0')
    return;
  if (!strcmp(cmd, "help") || !strcmp(cmd, "?"))
    printHelp();
  else if (!strcmp(cmd, "status"))
  {
    EngineState es = engineState(millis());
    Serial.printf("state=%s connected=%d engine=%s trip=%lu heap=%u min=%u uptime=%lu s\n", stateText(), (int)connected,
                  es == ENGINE_RUNNING ? "running" : (es == ENGINE_OFF ? "off" : "unknown"),
                  (unsigned long)tripCurrentId(), (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(),
                  millis() / 1000UL);
  }
  else if (!strcmp(cmd, "stats"))
    obdPrintStats(Serial);
  else if (!strcmp(cmd, "health"))
    healthPrintStatus(Serial);
  else if (!strcmp(cmd, "trips"))
    tripPrintList(Serial);
  else if (sscanf(cmd, "dump %lu", &id) == 1)
  {
    if (!tripPrintFile(Serial, (uint32_t)id, false))
      Serial.println("no such trip");
  }
  else if (sscanf(cmd, "sum %lu", &id) == 1)
  {
    if (!tripPrintFile(Serial, (uint32_t)id, true))
      Serial.println("no such trip");
  }
  else if (!strcmp(cmd, "wifi"))
    printWifi();
  else if (!strcmp(cmd, "wifitest"))
    runWifiTest();
  else if (!strncmp(cmd, "cloudtest https://", 18))
    runWifiTest(cmd + 10);
  else if (!strcmp(cmd, "sync"))
    runSyncTest();
#ifdef FAKE_CAR
  else if (!strcmp(cmd, "fake on") || !strcmp(cmd, "fake off"))
    fakeCarSet(cmd[6] == 'n');
  else if (!strcmp(cmd, "rec")) // как пункт меню RECORD
  {
    if (tripActive())
    {
      tripEnd("stopped from console");
      Serial.println("stopped");
    }
    else
    {
      const char *refused = tripStart(millis());
      Serial.println(refused ? refused : "recording");
    }
  }
#endif
  else if (!strcmp(cmd, "sendlogs"))
    runSendLogsTest();
  else if (!strcmp(cmd, "devkey")) // сам ключ не печатаем
    Serial.println(deviceKey().length() ? "device key is set" : "device key is not set");
  else if (!strncmp(cmd, "devkey ", 7))
    Serial.println(saveDeviceKey(cmd + 7) ? "saved" : "save failed");
  else if (!strncmp(cmd, "wifi1 ", 6))
    saveWifi(0, cmd + 6);
  else if (!strncmp(cmd, "wifi2 ", 6))
    saveWifi(1, cmd + 6);
  else if (!strcmp(cmd, "rmtrips"))
    tripEraseAll(Serial);
  else
    Serial.println("unknown command, try: help");
}

void serialCliInit() { lineLen = 0; }

void serialCliPoll()
{
  while (Serial.available() > 0)
  {
    char c = (char)Serial.read();
    if (c == '\r' || c == '\n')
    {
      lineBuf[lineLen] = '\0';
      lineLen = 0;
      runCommand(lineBuf);
    }
    else if (lineLen < sizeof(lineBuf) - 1)
      lineBuf[lineLen++] = c;
  }
}
