#include <unity.h>
#include <string.h>
#include "gauge_core/csv_row.h"

using namespace gc;

void setUp(void) {}
void tearDown(void) {}

void test_values_and_empty_cells(void)
{
    char buf[64];
    const float v[] = {812.5f, 0, -3.14159f};
    const bool have[] = {true, false, true};
    size_t n = csvRow(buf, sizeof(buf), 12345, v, have, 3);
    TEST_ASSERT_EQUAL_STRING("12345,812.50,,-3.14\n", buf);
    TEST_ASSERT_EQUAL(strlen(buf), n);
}

void test_row_that_does_not_fit_is_refused(void)
{
    char buf[12];
    const float v[] = {1.0f, 2.0f};
    const bool have[] = {true, true};
    TEST_ASSERT_EQUAL(0, csvRow(buf, sizeof(buf), 5, v, have, 2));
    TEST_ASSERT_EQUAL(0, csvRow(buf, 3, 123456, v, have, 0));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_values_and_empty_cells);
    RUN_TEST(test_row_that_does_not_fit_is_refused);
    return UNITY_END();
}
