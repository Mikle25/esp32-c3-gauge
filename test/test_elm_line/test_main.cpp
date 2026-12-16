#include <string.h>
#include <unity.h>
#include "gauge_core/elm_line.h"

using gc::ElmLineAssembler;

void setUp(void) {}
void tearDown(void) {}

// Подать строку; вернуть, сколько раз пришёл prompt
static int feedAll(ElmLineAssembler &a, const char *s, char *lastLine, size_t cap)
{
    int prompts = 0;
    for (; *s; ++s)
        if (a.feed(*s))
        {
            prompts++;
            if (lastLine)
            {
                strncpy(lastLine, a.line(), cap - 1);
                lastLine[cap - 1] = '\0';
            }
        }
    return prompts;
}

void test_single_response_strips_whitespace(void)
{
    ElmLineAssembler a;
    char line[64] = "";
    TEST_ASSERT_EQUAL_INT(1, feedAll(a, "62 43 00 80\r\r>", line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("62430080", line);
    TEST_ASSERT_EQUAL_UINT32(8, a.length());
}

void test_prompt_only_has_zero_length(void)
{
    ElmLineAssembler a;
    TEST_ASSERT_TRUE(a.feed('>'));
    TEST_ASSERT_EQUAL_UINT32(0, a.length());
    TEST_ASSERT_EQUAL_STRING("", a.line());
}

void test_multiline_is_concatenated(void)
{
    ElmLineAssembler a;
    char line[64] = "";
    feedAll(a, "SEARCHING...\r62430080\r\r>", line, sizeof(line));
    TEST_ASSERT_EQUAL_STRING("SEARCHING...62430080", line);
}

void test_multiframe_header_and_markers_removed(void)
{
    // реальный вид ответа на 1902FF: заголовок длины "00B", затем кадры "0:", "1:"
    ElmLineAssembler a;
    char line[64] = "";
    feedAll(a, "00B\r0: 59 02 FF 2A 82 00 08\r1: 29 DC 00 08\r\r>", line, sizeof(line));
    TEST_ASSERT_EQUAL_STRING("5902FF2A82000829DC0008", line);
}

void test_two_responses_in_a_row(void)
{
    ElmLineAssembler a;
    char line[64] = "";
    TEST_ASSERT_EQUAL_INT(2, feedAll(a, "7E00\r\r>NODATA\r\r>", line, sizeof(line)));
    TEST_ASSERT_EQUAL_STRING("NODATA", line);
}

void test_overflow_is_counted_and_line_is_capped(void)
{
    ElmLineAssembler a;
    for (int i = 0; i < 600; i++)
        a.feed('A');
    TEST_ASSERT_TRUE(a.feed('>'));
    TEST_ASSERT_EQUAL_UINT32(ElmLineAssembler::kMaxLine - 1, a.length());
    TEST_ASSERT_TRUE(a.overflows() > 0);
}

void test_reset_discards_partial_line(void)
{
    ElmLineAssembler a;
    a.feed('6');
    a.feed('2');
    a.reset();
    TEST_ASSERT_TRUE(a.feed('>'));
    TEST_ASSERT_EQUAL_UINT32(0, a.length());
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(test_single_response_strips_whitespace);
    RUN_TEST(test_prompt_only_has_zero_length);
    RUN_TEST(test_multiline_is_concatenated);
    RUN_TEST(test_multiframe_header_and_markers_removed);
    RUN_TEST(test_two_responses_in_a_row);
    RUN_TEST(test_overflow_is_counted_and_line_is_capped);
    RUN_TEST(test_reset_discards_partial_line);
    return UNITY_END();
}
