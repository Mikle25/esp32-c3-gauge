#include "gauge_core/settings.h"
#include <ArduinoJson.h>
#include <string.h>
#include "gauge_core/hex.h"

namespace gc
{
namespace
{
bool copyText(JsonVariantConst v, char *dst, size_t cap)
{
    const char *s = v.as<const char *>();
    if (!s || !*s || strlen(s) >= cap)
        return false;
    strcpy(dst, s);
    return true;
}

bool contains(const uint16_t *list, uint16_t pid)
{
    for (uint8_t i = 0; i < PAGE_PIDS; i++)
        if (list[i] == pid)
            return true;
    return false;
}

// Массив строк "4807" -> PID. Не больше PAGE_PIDS, без нулей и повторов.
bool readPids(JsonVariantConst v, uint16_t *out, uint8_t *count)
{
    JsonArrayConst a = v.as<JsonArrayConst>();
    if (a.isNull() || a.size() > PAGE_PIDS)
        return false;
    uint8_t n = 0;
    for (JsonVariantConst item : a)
    {
        const char *s = item.as<const char *>();
        if (!s || strlen(s) != 4 || !hexValid(s, 4))
            return false;
        uint16_t pid = (uint16_t)hexValue(s, 4);
        if (pid == 0 || contains(out, pid))
            return false;
        out[n++] = pid;
    }
    *count = n;
    return true;
}

bool readPage(JsonVariantConst v, Page &p)
{
    uint8_t n = 0, shown = 0, hidden = 0;
    if (!copyText(v["label"], p.label, sizeof(p.label)) || !readPids(v["pids"], p.paramPids, &n) || n == 0)
        return false;
    if (!v["show"].isNull())
    {
        if (!readPids(v["show"], p.oledPids, &shown) || shown != n)
            return false;
        for (uint8_t i = 0; i < n; i++)
            if (!contains(p.paramPids, p.oledPids[i]))
                return false;
    }
    return v["hideLabels"].isNull() || readPids(v["hideLabels"], p.hideLabels, &hidden);
}

bool readProfile(JsonVariantConst v, Profile &pr)
{
    JsonArrayConst pages = v["pages"].as<JsonArrayConst>();
    if (!copyText(v["name"], pr.name, sizeof(pr.name)) || pages.size() == 0 || pages.size() > MAX_PAGES)
        return false;
    for (JsonVariantConst page : pages)
        if (!readPage(page, pr.pages[pr.pageCount++]))
            return false;
    return true;
}

bool readNumber(JsonVariantConst v, float &out)
{
    if (!v.is<float>())
        return false;
    out = v.as<float>();
    return true;
}

bool readOverride(const char *key, JsonVariantConst v, PidOverride &o)
{
    if (strlen(key) != 4 || !hexValid(key, 4))
        return false;
    o.pid = (uint16_t)hexValue(key, 4);
    static const char *const TYPES[] = {"BITFIELD", "unsigned char", "signed char", "unsigned int",
                                        "signed int", "unsigned long", "signed long"};
    bool typeOk = false;
    if (copyText(v["data_type"], o.dataType, sizeof(o.dataType)))
        for (const char *type : TYPES)
            typeOk = typeOk || strcmp(type, o.dataType) == 0;
    const char *units = v["units"] | ""; // единиц может не быть
    if (strlen(units) >= sizeof(o.units))
        return false;
    strcpy(o.units, units);
    if (!v["decimals"].is<uint8_t>() || v["decimals"].as<uint8_t>() > 6)
        return false;
    o.decimals = v["decimals"].as<uint8_t>();
    return o.pid != 0 && typeOk && copyText(v["label"], o.label, sizeof(o.label)) &&
           readNumber(v["multiply"], o.multiply) && readNumber(v["divide"], o.divide) && o.divide != 0 &&
           readNumber(v["add"], o.add);
}

// "log" можно не указывать: так выглядят настройки, опубликованные до появления RECORD
bool readLog(JsonVariantConst v, LogConfig &log)
{
    log.intervalMs = DEFAULT_LOG_INTERVAL_MS;
    log.count = sizeof(DEFAULT_LOG_PIDS) / sizeof(DEFAULT_LOG_PIDS[0]);
    memcpy(log.pids, DEFAULT_LOG_PIDS, sizeof(DEFAULT_LOG_PIDS));
    if (v.isNull())
        return true;
    JsonArrayConst a = v["pids"].as<JsonArrayConst>();
    if (a.isNull() || a.size() == 0 || a.size() > MAX_LOG_PIDS || !v["intervalMs"].is<uint32_t>())
        return false;
    uint8_t n = 0;
    for (JsonVariantConst item : a)
    {
        const char *s = item.as<const char *>();
        if (!s || strlen(s) != 4 || !hexValid(s, 4))
            return false;
        const uint16_t pid = (uint16_t)hexValue(s, 4);
        for (uint8_t i = 0; i < n; i++)
            if (log.pids[i] == pid)
                return false;
        if (pid == 0)
            return false;
        log.pids[n++] = pid;
    }
    log.count = n;
    log.intervalMs = v["intervalMs"].as<uint32_t>();
    return log.intervalMs <= MAX_LOG_INTERVAL_MS && log.intervalMs >= minLogInterval(n);
}

bool pidCountFits(const Settings &s)
{
    uint16_t seen[MAX_SETTINGS_PIDS];
    uint8_t n = 0;
    for (uint8_t i = 0; i < s.log.count; i++) // записываемые тоже занимают слоты значений
    {
        if (n == MAX_SETTINGS_PIDS)
            return false;
        seen[n++] = s.log.pids[i];
    }
    for (uint8_t i = 0; i < s.profileCount; i++)
        for (uint8_t j = 0; j < s.profiles[i].pageCount; j++)
            for (uint16_t pid : s.profiles[i].pages[j].paramPids)
            {
                uint8_t k = 0;
                while (k < n && seen[k] != pid)
                    k++;
                if (pid == 0 || k < n)
                    continue;
                if (n == MAX_SETTINGS_PIDS)
                    return false;
                seen[n++] = pid;
            }
    return true;
}

bool readSettings(const char *json, size_t len, Settings &out)
{
    JsonDocument doc;
    if (deserializeJson(doc, json, len) || doc["schemaVersion"].as<uint32_t>() != SETTINGS_SCHEMA_VERSION)
        return false;
    JsonArrayConst profiles = doc["profiles"].as<JsonArrayConst>();
    if (profiles.size() == 0 || profiles.size() > MAX_PROFILES)
        return false;
    out.revision = doc["revision"].as<uint32_t>();
    if (!readLog(doc["log"], out.log))
        return false;
    for (JsonVariantConst profile : profiles)
        if (!readProfile(profile, out.profiles[out.profileCount++]))
            return false;
    // "отключён" — только про выбор в админке: тревоги и журнал берут строку таблицы как есть
    for (JsonPairConst item : doc["pids"].as<JsonObjectConst>())
        if (!(item.value()["disabled"] | false) &&
            (out.overrideCount == MAX_PID_OVERRIDES ||
            !readOverride(item.key().c_str(), item.value(), out.overrides[out.overrideCount++])))
            return false;
    return pidCountFits(out);
}
} // namespace

bool parseSettings(const char *json, size_t len, Settings &out)
{
    memset(&out, 0, sizeof(out));
    if (readSettings(json, len, out))
        return true;
    out.profileCount = 0;
    return false;
}
} // namespace gc
