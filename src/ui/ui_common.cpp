#include "ui/ui_common.h"
#include "app/device_state.h"
#include "ble/ble_transport.h"
#include "config/timing_config.h"
#include "health/health_monitor.h"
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

AlertView getAlertView()
{
    AlertView v;
    v.banner = v.critical = v.glyph = false;
    v.text[0] = '\0';
    uint32_t now = millis();
    HealthBanner b = healthBanner(now);
    gc::Severity worst = healthWorst();
    if (b.show)
    {
        v.banner = true;
        v.critical = (b.sev == gc::SEV_CRIT);
        snprintf(v.text, sizeof(v.text), "%s", b.title);
    }
    else if (worst >= gc::SEV_WARN)
    {
        v.glyph = true;
        v.critical = (worst == gc::SEV_CRIT);
    }
    return v;
}

void healthItemText(uint8_t idx, char *buf, size_t sz)
{
    if (idx >= healthListCount())
    {
        snprintf(buf, sz, "BACK");
        return;
    }
    size_t r = healthListRule(idx);
    const gc::HealthEngine &he = healthEngine();
    gc::Severity sev = he.severity(r);
    const char *mark = sev == gc::SEV_CRIT ? "!!" : (sev == gc::SEV_WARN ? "!" : (he.metricValid(r) ? "ok" : "--"));
    snprintf(buf, sz, "%.11s %s", he.rule(r).title, mark);
}
