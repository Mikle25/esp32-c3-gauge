#include "app/serial_cli.h"
#include <Arduino.h>
#include <stdio.h>
#include <string.h>
#include "app/device_state.h"
#include "ble/ble_transport.h"
#include "health/health_monitor.h"
#include "obd/engine_state.h"
#include "obd/obd_poller.h"
#include "trip/trip_log.h"

static char lineBuf[48];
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
