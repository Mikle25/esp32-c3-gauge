#include "ui/ui_common.h"
#include "app/device_state.h"
#include "ble/ble_transport.h"
#include "config/timing_config.h"
#include "obd/dtc.h"
#include "obd/pid_database.h"

void formatValue(char *buf, size_t sz, const OBDParameter *param)
{
    if (!paramHasValue(*param))
    {
        snprintf(buf, sz, "---");
        return;
    }
    float v = paramDisplayValue(*param);
    if (param->decimals == 0)
        snprintf(buf, sz, "%.0f", v);
    else if (param->decimals == 1)
        snprintf(buf, sz, "%.1f", v);
    else
        snprintf(buf, sz, "%.2f", v);
}

LinkStatus getLinkStatus()
{
    if (connected)
        return LINK_CONNECTED;
    return (deviceState == STATE_WAIT_RESCAN) ? LINK_WAITING : LINK_SEARCHING;
}

bool blinkPhaseOn() { return (millis() / MENU_BLINK_MS) % 2; }

uint16_t dtcShortCode(uint8_t idx) { return (uint16_t)(dtcList[idx].code >> 8); }

char dtcStatusChar(uint8_t idx)
{
    if (dtcList[idx].status & 0x08)
        return 'C';
    if (dtcList[idx].status & 0x04)
        return 'P';
    return ' ';
}
