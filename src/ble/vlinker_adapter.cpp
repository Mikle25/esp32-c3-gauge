#include "hal/log.h"
#include "ble/vlinker_adapter.h"
#include <Arduino.h>
#include <string.h>
#include "ble/ble_transport.h"
#include "config/timing_config.h"

// Последняя команда (1003) должна вернуть положительный ответ "5003".
static const char *const INIT_COMMANDS[] = {
    "AT E0", "AT H0", "AT CAF1", "AT S0", "AT L0", "AT AT 1", "AT ST 64",
    "AT PB C1 01", "AT SP B", "AT BI", "AT CM 600",
    "AT CRA 612", "AT SH 6F1", "AT CEA 12",
    "AT FC SH 6F1", "AT FC SD 12300F02", "AT FC SM 1",
    "1003", // DiagnosticSessionControl: extended
};
static constexpr uint8_t COMMAND_COUNT = sizeof(INIT_COMMANDS) / sizeof(INIT_COMMANDS[0]);

static uint8_t cmdIndex = 0;
static bool cmdSent = false;
static unsigned long startAt = 0;
static unsigned long sentAt = 0;

void adapterInitStart()
{
  LOGI("INIT", "Конфигурация vLinker под блок DME (0x12)");
  cmdIndex = 0;
  cmdSent = false;
  startAt = millis() + CONNECT_SETTLE_MS;
}

AdapterInitStatus adapterInitStep()
{
  if (!connected)
  {
    LOGE("INIT", "FAILED: connection lost");
    return ADAPTER_INIT_FAILED;
  }

  unsigned long now = millis();

  if (!cmdSent)
  {
    if ((long)(now - startAt) < 0)
      return ADAPTER_INIT_RUNNING;
    if (!bleSendLine(INIT_COMMANDS[cmdIndex]))
    {
      LOGE("INIT", "FAILED: not connected or no characteristic");
      return ADAPTER_INIT_FAILED;
    }
    cmdSent = true;
    sentAt = now;
    return ADAPTER_INIT_RUNNING;
  }

  bool ready = bleResponseReady();
  if (!ready && now - sentAt < INIT_CMD_TIMEOUT_MS)
    return ADAPTER_INIT_RUNNING;

  LOGI("AT", "%-18s -> ok=%d resp='%s'", INIT_COMMANDS[cmdIndex],
                (int)ready, bleResponseLog());

  if (cmdIndex == COMMAND_COUNT - 1)
  {
    if (ready && strstr(bleResponseLog(), "5003") != nullptr)
    {
      LOGI("INIT", "СЕССИЯ 10 03 АКТИВИРОВАНА НА МОТОРЕ!");
      return ADAPTER_INIT_OK;
    }
    LOGE("INIT", "FAILED: сессия 10 03 не активирована (двигатель выключен?)");
    return ADAPTER_INIT_FAILED;
  }

  cmdIndex++;
  cmdSent = false;
  startAt = now;
  return ADAPTER_INIT_RUNNING;
}
