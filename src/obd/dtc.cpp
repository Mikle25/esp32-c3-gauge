#include "hal/log.h"
#include "obd/dtc.h"
#include "app/fake_car.h"
#include "ble/ble_transport.h"
#include "config/timing_config.h"
#include "obd/obd_poller.h"
#include "gauge_core/uds.h"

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
#ifdef FAKE_CAR
  if (fakeCarOn()) // проверка на столе: две ошибки, как будто их прислала машина
  {
    clearDTCs();
    parseDTCResponse("5902FF191C01080212080C");
    return true;
  }
#endif
  if (!connected || isAwaitingPollResponse())
    return false;

  pausePidPolling();
  clearDTCs();
  dtcScanActive = true;
  dtcScanStartMs = millis();

  // 19 02 FF — ReportDTCByStatusMask, все статусы
  LOGI("DTC", "request '1902FF'");
  if (!obdSendRequest(REQ_DTC, "1902FF", DTC_SCAN_TIMEOUT_MS))
  {
    dtcScanActive = false;
    resumePidPolling();
    return false;
  }
  return true;
}

void parseDTCResponse(const char *line)
{
  // line без пробелов, например "5902FF2A82000829DC0008..."
  LOGI("DTC", "raw response '%s'", line);

  gc::DtcRecord recs[MAX_DTCS];
  size_t n = 0;
  if (!gc::parseDtcResponse(line, recs, MAX_DTCS, &n))
    return;

  dtcCount = (uint8_t)n;
  for (uint8_t i = 0; i < dtcCount; i++)
  {
    dtcList[i].code = recs[i].code;
    dtcList[i].status = recs[i].status;
  }

  dtcScanActive = false;
  dtcScanDone = true;
  resumePidPolling();

  LOGI("DTC", "parsed %d codes", dtcCount);
  for (uint8_t i = 0; i < dtcCount; i++)
    LOGI("DTC", "  #%u %06X status=%02X", i, (unsigned)dtcList[i].code, dtcList[i].status);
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
