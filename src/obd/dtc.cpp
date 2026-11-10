#include "hal/log.h"
#include "obd/dtc.h"
#include "ble/ble_transport.h"
#include "config/timing_config.h"
#include "obd/obd_poller.h"

DTC dtcList[MAX_DTCS];
uint8_t dtcCount = 0;
bool dtcScanDone = false;
bool dtcScanActive = false;
uint32_t dtcScanStartMs = 0;

void clearDTCs()
{
  dtcCount = 0;
  dtcScanDone = false;
  dtcScanActive = false;
  memset(dtcList, 0, sizeof(dtcList));
}

bool requestDTCs()
{
  if (!connected || isAwaitingPollResponse())
    return false;

  pausePidPolling();
  clearDTCs();
  dtcScanActive = true;
  dtcScanStartMs = millis();

  // 19 02 FF — ReportDTCByStatusMask, все статусы
  LOGI("DTC", "request '1902FF'");
  sendObdRequest("1902FF");
  return true;
}

void parseDTCResponse(const String &line)
{
  // line без пробелов, например "5902FF2A82000829DC0008..."
  LOGI("DTC", "raw response '%s'", line.c_str());
  int idx = line.indexOf("5902");
  if (idx == -1)
    return;

  int pos = idx + 4 + 2; // "5902" + AvailMask (1 байт)
  dtcCount = 0;

  // Каждый DTC: 3 байта кода + 1 байт статуса = 8 hex-символов
  while (pos + 8 <= (int)line.length() && dtcCount < MAX_DTCS)
  {
    dtcList[dtcCount].code = strtoul(line.substring(pos, pos + 6).c_str(), nullptr, 16);
    dtcList[dtcCount].status = (uint8_t)strtoul(line.substring(pos + 6, pos + 8).c_str(), nullptr, 16);
    dtcCount++;
    pos += 8;
  }

  dtcScanActive = false;
  dtcScanDone = true;
  resumePidPolling();

  LOGI("DTC", "parsed %d codes", dtcCount);
  for (uint8_t i = 0; i < dtcCount; i++)
    LOGI("DTC", "  #%u %06X status=%02X", i, dtcList[i].code, dtcList[i].status);
}

void checkDtcTimeout()
{
  if (dtcScanActive && (millis() - dtcScanStartMs > DTC_SCAN_TIMEOUT_MS))
  {
    dtcScanActive = false;
    dtcScanDone = true; // UI покажет "нет ответа"
    resumePidPolling();
    LOGW("DTC", "timeout");
  }
}
