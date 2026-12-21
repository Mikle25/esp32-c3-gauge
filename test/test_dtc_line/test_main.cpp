#include <unity.h>
#include "gauge_core/dtc_line.h"

using namespace gc;

void setUp(void) {}
void tearDown(void) {}

void test_match_skip_and_stop(void)
{
    char text[16];
    TEST_ASSERT_EQUAL(0, matchDtcLine("021208 DME coding", 0x29E000, text, sizeof(text)));
    TEST_ASSERT_EQUAL(1, matchDtcLine("29E000 Mixture too lean\r", 0x29E000, text, sizeof(text)));
    TEST_ASSERT_EQUAL_STRING("Mixture too lea", text); // не длиннее буфера
    TEST_ASSERT_EQUAL(-1, matchDtcLine("29E001 other", 0x29E000, text, sizeof(text)));
}

void test_broken_line_stops_the_search(void)
{
    char text[8];
    TEST_ASSERT_EQUAL(-1, matchDtcLine("", 1, text, sizeof(text)));
    TEST_ASSERT_EQUAL(-1, matchDtcLine("29E0 x", 1, text, sizeof(text)));
    TEST_ASSERT_EQUAL(-1, matchDtcLine("29E000x", 0x29E000, text, sizeof(text)));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_match_skip_and_stop);
    RUN_TEST(test_broken_line_stops_the_search);
    return UNITY_END();
}
