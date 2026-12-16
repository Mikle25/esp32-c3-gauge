#include "gauge_core/uds.h"
#include <string.h>
#include "gauge_core/hex.h"

namespace gc
{
static bool startsWithCI(const char *s, const char *prefix)
{
    for (; *prefix; ++s, ++prefix)
    {
        char a = *s, b = *prefix;
        if (a >= 'a' && a <= 'z') a = (char)(a - 'a' + 'A');
        if (b >= 'a' && b <= 'z') b = (char)(b - 'a' + 'A');
        if (a != b)
            return false;
    }
    return true;
}

const char *skipAdapterPrefix(const char *line)
{
    static const char kSearching[] = "SEARCHING...";
    if (startsWithCI(line, kSearching))
        return line + sizeof(kSearching) - 1;
    return line;
}

// Ошибки самого адаптера (ELM-совместимые), приходят текстом без пробелов
bool isAdapterErrorText(const char *line)
{
    static const char *const kErrors[] = {"NODATA", "?",         "CANERROR",  "BUSBUSY", "BUSERROR",  "BUFFERFULL",
                                          "UNABLETOCONNECT", "STOPPED", "ERROR", "FBERROR", "DATAERROR"};
    for (size_t i = 0; i < sizeof(kErrors) / sizeof(kErrors[0]); i++)
        if (strstr(line, kErrors[i]) != nullptr)
            return true;
    return false;
}

ResponseKind classifyResponse(const char *line)
{
    const char *p = skipAdapterPrefix(line);
    if (*p == '\0')
        return RK_NONE;
    if (startsWithCI(p, "62")) return RK_READ_DID;
    if (startsWithCI(p, "59")) return RK_DTC;
    if (startsWithCI(p, "7F")) return RK_NEGATIVE;
    if (startsWithCI(p, "7E")) return RK_TESTER_PRESENT;
    if (startsWithCI(p, "50")) return RK_SESSION;
    if (isAdapterErrorText(p)) return RK_ADAPTER_ERROR;
    return RK_UNKNOWN;
}

bool parseNegative(const char *line, uint8_t *service, uint8_t *nrc)
{
    const char *p = skipAdapterPrefix(line);
    if (!startsWithCI(p, "7F") || !hexValid(p, 6))
        return false;
    if (service) *service = hexByte(p[2], p[3]);
    if (nrc) *nrc = hexByte(p[4], p[5]);
    return true;
}

const char *nrcName(uint8_t nrc)
{
    switch (nrc)
    {
    case 0x10: return "generalReject";
    case 0x11: return "serviceNotSupported";
    case 0x12: return "subFunctionNotSupported";
    case 0x13: return "incorrectMessageLength";
    case 0x14: return "responseTooLong";
    case 0x21: return "busyRepeatRequest";
    case 0x22: return "conditionsNotCorrect";
    case 0x24: return "requestSequenceError";
    case 0x31: return "requestOutOfRange (PID не поддерживается)";
    case 0x33: return "securityAccessDenied";
    case 0x78: return "responsePending";
    case 0x7F: return "serviceNotSupportedInActiveSession";
    default:   return "?";
    }
}

ReadResult parseReadByDid(const char *line, DidLookupFn lookup, void *ctx, DidValue *out, size_t maxOut)
{
    ReadResult r = {RS_NOT_READ_RESPONSE, 0, 0};
    if (!line || !lookup)
        return r;

    const char *base = skipAdapterPrefix(line);
    if (!startsWithCI(base, "62"))
        return r;

    const size_t total = strlen(base);
    size_t pos = 2;
    r.status = RS_NO_DATA;

    while (r.count < maxOut && pos < total)
    {
        if (!hexValid(base + pos, 4)) // мусор или хвост короче DID
        {
            if (r.count == 0)
                r.status = RS_TRUNCATED;
            break;
        }
        uint16_t did = (uint16_t)hexValue(base + pos, 4);

        DidInfo info = {0, false};
        if (!lookup(did, &info, ctx) || info.len == 0 || info.len > 4)
        {
            r.status = RS_UNKNOWN_DID;
            break;
        }

        const size_t need = pos + 4 + (size_t)info.len * 2;
        if (total < need || !hexValid(base + pos + 4, (size_t)info.len * 2))
        {
            r.status = RS_TRUNCATED;
            break;
        }

        uint32_t v = hexValue(base + pos + 4, (size_t)info.len * 2);
        int64_t raw;
        if (info.isSigned)
        {
            switch (info.len)
            {
            case 1:  raw = (int8_t)v; break;
            case 2:  raw = (int16_t)v; break;
            default: raw = (int32_t)v; break;
            }
        }
        else
            raw = (int64_t)v;

        out[r.count].did = did;
        out[r.count].raw = raw;
        r.count++;
        pos = need;
        r.status = RS_OK;
    }
    r.consumed = pos;
    return r;
}

float applyFormula(int64_t raw, bool bitfield, float mul, float div, float add)
{
    if (bitfield || div == 0.0f)
        return (float)raw;
    return (((float)raw * mul) / div) + add;
}

bool parseDtcResponse(const char *line, DtcRecord *out, size_t maxOut, size_t *count)
{
    if (count) *count = 0;
    if (!line)
        return false;
    const char *p = skipAdapterPrefix(line);
    if (!startsWithCI(p, "5902"))
        return false;

    const size_t total = strlen(p);
    size_t pos = 4 + 2; // "5902" + AvailabilityMask (1 байт)
    size_t n = 0;
    while (pos + 8 <= total && n < maxOut)
    {
        if (!hexValid(p + pos, 8))
            break;
        out[n].code = hexValue(p + pos, 6);
        out[n].status = (uint8_t)hexValue(p + pos + 6, 2);
        n++;
        pos += 8;
    }
    if (count) *count = n;
    return true;
}
} // namespace gc
