#pragma once
#include <stddef.h>
#include <stdint.h>

namespace gc
{
// ---------- классификация строки ответа ----------
enum ResponseKind : uint8_t
{
    RK_NONE,           // пустая строка
    RK_READ_DID,       // 62 ..  — положительный ответ ReadDataByIdentifier
    RK_DTC,            // 59 ..  — ответ ReadDTCInformation
    RK_NEGATIVE,       // 7F SS NRC
    RK_TESTER_PRESENT, // 7E ..
    RK_SESSION,        // 50 ..  — DiagnosticSessionControl
    RK_ADAPTER_ERROR,  // NO DATA, CAN ERROR, ... — текст самого адаптера
    RK_UNKNOWN
};

// Адаптер при первом запросе может дописать "SEARCHING..." перед данными — пропускаем префикс
const char *skipAdapterPrefix(const char *line);
ResponseKind classifyResponse(const char *line);
bool isAdapterErrorText(const char *line);

// 7F SS NRC
bool parseNegative(const char *line, uint8_t *service, uint8_t *nrc);
const char *nrcName(uint8_t nrc);

// ---------- ReadDataByIdentifier (0x22) ----------
struct DidInfo
{
    uint8_t len;     // длина данных, байт (1, 2, 4)
    bool isSigned;
};
// Возвращает false, если такого DID нет в базе (длина неизвестна -> разбор останавливается)
typedef bool (*DidLookupFn)(uint16_t did, DidInfo *out, void *ctx);

struct DidValue
{
    uint16_t did;
    int64_t raw;
};

enum ReadStatus : uint8_t
{
    RS_OK,                 // разобран хотя бы один DID
    RS_NOT_READ_RESPONSE,  // строка не начинается с 62
    RS_NO_DATA,            // 62 есть, DID нет
    RS_TRUNCATED,          // данные обрезаны (часть DID могла быть разобрана до этого)
    RS_UNKNOWN_DID         // встретился DID, которого нет в базе (остаток не разобран)
};

struct ReadResult
{
    ReadStatus status;
    size_t count;     // сколько значений записано в out
    size_t consumed;  // сколько символов строки разобрано (для диагностики хвоста)
};

// "62 DID1 data1 DID2 data2 ..." (hex без пробелов). Значения — по порядку в ответе.
// В отличие от привязки к ранее отправленному запросу, ответ разбирается по собственным DID.
ReadResult parseReadByDid(const char *line, DidLookupFn lookup, void *ctx, DidValue *out, size_t maxOut);

// Пересчёт сырого значения: (raw * mul) / div + add; для битовых полей и div == 0 — сырое значение
float applyFormula(int64_t raw, bool bitfield, float mul, float div, float add);

// ---------- ReadDTCInformation (0x19 02) ----------
struct DtcRecord
{
    uint32_t code;   // 3 байта
    uint8_t status;
};
// "59 02 <availabilityMask> {3 байта кода + 1 байт статуса}*"
// false — ответ не 5902; true — разобрано *count записей (может быть 0)
bool parseDtcResponse(const char *line, DtcRecord *out, size_t maxOut, size_t *count);
} // namespace gc
