#include <math.h>
#include <string.h>
#include <unity.h>
#include "gauge_core/smoothing.h"
#include "gauge_core/uds.h"

using namespace gc;

void setUp(void) {}
void tearDown(void) {}

// Мини-база DID для тестов
static bool lookup(uint16_t did, DidInfo *out, void *)
{
    switch (did)
    {
    case 0x4300: out->len = 1; out->isSigned = false; return true; // coolant
    case 0x4205: out->len = 2; out->isSigned = false; return true; // boost
    case 0x586F: out->len = 2; out->isSigned = true;  return true; // oil pressure
    case 0x4403: out->len = 4; out->isSigned = false; return true; // unsigned long
    case 0x4408: out->len = 1; out->isSigned = true;  return true; // signed char
    }
    return false;
}

static ReadResult parse(const char *line, DidValue *v, size_t max = 8) { return parseReadByDid(line, lookup, nullptr, v, max); }

void test_single_did(void)
{
    DidValue v[4];
    ReadResult r = parse("62430080", v, 4);
    TEST_ASSERT_EQUAL_INT(RS_OK, r.status);
    TEST_ASSERT_EQUAL_UINT32(1, r.count);
    TEST_ASSERT_EQUAL_UINT16(0x4300, v[0].did);
    TEST_ASSERT_TRUE(v[0].raw == 0x80);
    TEST_ASSERT_EQUAL_UINT32(8, r.consumed);
}

void test_two_dids_in_one_response(void)
{
    DidValue v[4];
    ReadResult r = parse("6242056400430080", v, 4);
    TEST_ASSERT_EQUAL_INT(RS_OK, r.status);
    TEST_ASSERT_EQUAL_UINT32(2, r.count);
    TEST_ASSERT_EQUAL_UINT16(0x4205, v[0].did);
    TEST_ASSERT_TRUE(v[0].raw == 0x6400);
    TEST_ASSERT_EQUAL_UINT16(0x4300, v[1].did);
    TEST_ASSERT_TRUE(v[1].raw == 0x80);
}

void test_order_comes_from_response_not_from_request(void)
{
    // ответ может прийти в другом порядке, чем запрашивали — разбор по собственным DID
    DidValue v[4];
    ReadResult r = parse("624300804205" "0100", v, 4);
    TEST_ASSERT_EQUAL_UINT32(2, r.count);
    TEST_ASSERT_EQUAL_UINT16(0x4300, v[0].did);
    TEST_ASSERT_EQUAL_UINT16(0x4205, v[1].did);
}

void test_signed_and_unsigned_decoding(void)
{
    DidValue v[2];
    parse("62586FFF9C", v, 2);
    TEST_ASSERT_TRUE(v[0].raw == -100);
    parse("624408FE", v, 2);
    TEST_ASSERT_TRUE(v[0].raw == -2);
    parse("624403FFFFFFFF", v, 2);
    TEST_ASSERT_TRUE(v[0].raw == 4294967295LL);
}

void test_lowercase_and_adapter_prefix(void)
{
    DidValue v[2];
    ReadResult r = parse("624300ab", v, 2);
    TEST_ASSERT_EQUAL_UINT32(1, r.count);
    TEST_ASSERT_TRUE(v[0].raw == 0xAB);
    r = parse("SEARCHING...62430080", v, 2);
    TEST_ASSERT_EQUAL_INT(RS_OK, r.status);
    TEST_ASSERT_TRUE(v[0].raw == 0x80);
}

void test_truncated_response(void)
{
    DidValue v[4];
    ReadResult r = parse("6242056", v, 4);
    TEST_ASSERT_EQUAL_INT(RS_TRUNCATED, r.status);
    TEST_ASSERT_EQUAL_UINT32(0, r.count);

    // первый DID целый, второй обрезан: первый всё равно отдаём
    r = parse("62420564004300", v, 4);
    TEST_ASSERT_EQUAL_INT(RS_TRUNCATED, r.status);
    TEST_ASSERT_EQUAL_UINT32(1, r.count);
    TEST_ASSERT_EQUAL_UINT16(0x4205, v[0].did);
}

void test_unknown_did_stops_parsing(void)
{
    DidValue v[4];
    ReadResult r = parse("6242056400FFFF12", v, 4);
    TEST_ASSERT_EQUAL_INT(RS_UNKNOWN_DID, r.status);
    TEST_ASSERT_EQUAL_UINT32(1, r.count);
}

void test_not_a_read_response(void)
{
    DidValue v[2];
    TEST_ASSERT_EQUAL_INT(RS_NOT_READ_RESPONSE, parse("7F2231", v, 2).status);
    TEST_ASSERT_EQUAL_INT(RS_NOT_READ_RESPONSE, parse("NODATA", v, 2).status);
    TEST_ASSERT_EQUAL_INT(RS_NO_DATA, parse("62", v, 2).status);
}

void test_max_out_is_respected(void)
{
    DidValue v[1];
    ReadResult r = parse("6242056400430080", v, 1);
    TEST_ASSERT_EQUAL_UINT32(1, r.count);
}

void test_classify(void)
{
    TEST_ASSERT_EQUAL_INT(RK_READ_DID, classifyResponse("62430080"));
    TEST_ASSERT_EQUAL_INT(RK_READ_DID, classifyResponse("SEARCHING...62430080"));
    TEST_ASSERT_EQUAL_INT(RK_DTC, classifyResponse("5902FF"));
    TEST_ASSERT_EQUAL_INT(RK_NEGATIVE, classifyResponse("7F2231"));
    TEST_ASSERT_EQUAL_INT(RK_TESTER_PRESENT, classifyResponse("7E00"));
    TEST_ASSERT_EQUAL_INT(RK_SESSION, classifyResponse("5003003201F4"));
    TEST_ASSERT_EQUAL_INT(RK_ADAPTER_ERROR, classifyResponse("NODATA"));
    TEST_ASSERT_EQUAL_INT(RK_ADAPTER_ERROR, classifyResponse("CANERROR"));
    TEST_ASSERT_EQUAL_INT(RK_ADAPTER_ERROR, classifyResponse("?"));
    TEST_ASSERT_EQUAL_INT(RK_UNKNOWN, classifyResponse("OK"));
    TEST_ASSERT_EQUAL_INT(RK_NONE, classifyResponse(""));
    TEST_ASSERT_EQUAL_INT(RK_NONE, classifyResponse("SEARCHING..."));
}

void test_negative_response(void)
{
    uint8_t svc = 0, nrc = 0;
    TEST_ASSERT_TRUE(parseNegative("7F2231", &svc, &nrc));
    TEST_ASSERT_EQUAL_UINT8(0x22, svc);
    TEST_ASSERT_EQUAL_UINT8(0x31, nrc);
    TEST_ASSERT_FALSE(parseNegative("7F22", &svc, &nrc));
    TEST_ASSERT_FALSE(parseNegative("62430080", &svc, &nrc));
    TEST_ASSERT_EQUAL_STRING("responsePending", nrcName(0x78));
}

void test_formulas(void)
{
    // coolant: raw 0x80 * 0.75 - 48 = 48 °C
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 48.0f, applyFormula(0x80, false, 0.75f, 1.0f, -48.0f));
    // signed oil pressure: -100 * 0.001 = -0.1 bar
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, -0.1f, applyFormula(-100, false, 0.001f, 1.0f, 0.0f));
    // boost: 25600 * 0.02 / 256 = 2.0 bar
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 2.0f, applyFormula(25600, false, 0.02f, 256.0f, 0.0f));
    // битовое поле и деление на ноль — сырое значение
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 5.0f, applyFormula(5, true, 3.0f, 2.0f, 1.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 5.0f, applyFormula(5, false, 3.0f, 0.0f, 1.0f));
}

void test_dtc_parse(void)
{
    DtcRecord d[4];
    size_t n = 99;
    TEST_ASSERT_TRUE(parseDtcResponse("5902FF2A82000829DC0008", d, 4, &n));
    TEST_ASSERT_EQUAL_UINT32(2, n);
    TEST_ASSERT_EQUAL_HEX32(0x2A8200, d[0].code);
    TEST_ASSERT_EQUAL_HEX8(0x08, d[0].status);
    TEST_ASSERT_EQUAL_HEX32(0x29DC00, d[1].code);

    TEST_ASSERT_TRUE(parseDtcResponse("5902FF", d, 4, &n)); // ошибок нет
    TEST_ASSERT_EQUAL_UINT32(0, n);

    TEST_ASSERT_TRUE(parseDtcResponse("5902FF2A82000829DC0008", d, 1, &n)); // лимит
    TEST_ASSERT_EQUAL_UINT32(1, n);

    TEST_ASSERT_TRUE(parseDtcResponse("5902FF2A820008" "29DC", d, 4, &n)); // хвост короче записи
    TEST_ASSERT_EQUAL_UINT32(1, n);

    TEST_ASSERT_FALSE(parseDtcResponse("62430080", d, 4, &n));
    TEST_ASSERT_EQUAL_UINT32(0, n);
}

void test_smoothing(void)
{
    TEST_ASSERT_EQUAL_FLOAT(10.0f, smoothStep(0.0f, 10.0f, 100, 0));  // tau=0 — без сглаживания
    TEST_ASSERT_EQUAL_FLOAT(3.0f, smoothStep(3.0f, 10.0f, 0, 500));   // dt=0 — без изменений
    // dt == tau: 1 - 1/e = 63.2%
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 6.32f, smoothStep(0.0f, 10.0f, 500, 500));
    // очень большой dt — почти полностью новое значение
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 10.0f, smoothStep(0.0f, 10.0f, 60000, 500));
    // результат между старым и новым и монотонно приближается
    float a = smoothStep(0.0f, 10.0f, 100, 500);
    float b = smoothStep(0.0f, 10.0f, 200, 500);
    TEST_ASSERT_TRUE(a > 0.0f && a < b && b < 10.0f);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(test_single_did);
    RUN_TEST(test_two_dids_in_one_response);
    RUN_TEST(test_order_comes_from_response_not_from_request);
    RUN_TEST(test_signed_and_unsigned_decoding);
    RUN_TEST(test_lowercase_and_adapter_prefix);
    RUN_TEST(test_truncated_response);
    RUN_TEST(test_unknown_did_stops_parsing);
    RUN_TEST(test_not_a_read_response);
    RUN_TEST(test_max_out_is_respected);
    RUN_TEST(test_classify);
    RUN_TEST(test_negative_response);
    RUN_TEST(test_formulas);
    RUN_TEST(test_dtc_parse);
    RUN_TEST(test_smoothing);
    return UNITY_END();
}
