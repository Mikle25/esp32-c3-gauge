#include <unity.h>
#include "gauge_core/manifest.h"

using namespace gc;

void setUp(void) {}
void tearDown(void) {}

void test_reads_versions_in_order(void)
{
    char v[4][VERSION_LEN];
    TEST_ASSERT_EQUAL(2, parseManifest("1.2.0\n1.1.0\n", v, 4));
    TEST_ASSERT_EQUAL_STRING("1.2.0", v[0]);
    TEST_ASSERT_EQUAL_STRING("1.1.0", v[1]);
}

void test_tolerates_crlf_blank_lines_and_no_final_newline(void)
{
    char v[4][VERSION_LEN];
    TEST_ASSERT_EQUAL(2, parseManifest("\r\n1.2.0\r\n\r\n1.0.0", v, 4));
    TEST_ASSERT_EQUAL_STRING("1.0.0", v[1]);
}

// Версия попадает в URL: всё, кроме цифр и точек, отбрасывается
void test_rejects_unsafe_lines(void)
{
    char v[4][VERSION_LEN];
    TEST_ASSERT_EQUAL(1, parseManifest("<html>\n../../x\n1.0 0\n123456789012345678\n2.0.0\n", v, 4));
    TEST_ASSERT_EQUAL_STRING("2.0.0", v[0]);
}

void test_stops_at_capacity(void)
{
    char v[2][VERSION_LEN];
    TEST_ASSERT_EQUAL(2, parseManifest("3.0.0\n2.0.0\n1.0.0\n", v, 2));
}

void test_empty(void)
{
    char v[2][VERSION_LEN];
    TEST_ASSERT_EQUAL(0, parseManifest("", v, 2));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_reads_versions_in_order);
    RUN_TEST(test_tolerates_crlf_blank_lines_and_no_final_newline);
    RUN_TEST(test_rejects_unsafe_lines);
    RUN_TEST(test_stops_at_capacity);
    RUN_TEST(test_empty);
    return UNITY_END();
}
