#include <string.h>
#include <unity.h>
#include "gauge_core/trip_stats.h"

using namespace gc;

void setUp(void) {}
void tearDown(void) {}

void test_running_stat(void)
{
    RunningStat s;
    TEST_ASSERT_EQUAL_UINT32(0, s.n);
    s.add(10);
    s.add(20);
    s.add(30);
    TEST_ASSERT_EQUAL_UINT32(3, s.n);
    TEST_ASSERT_EQUAL_FLOAT(10, s.min);
    TEST_ASSERT_EQUAL_FLOAT(30, s.max);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 20, s.mean);
    s.reset();
    TEST_ASSERT_EQUAL_UINT32(0, s.n);
}

void test_running_stat_negative_and_single(void)
{
    RunningStat s;
    s.add(-5);
    TEST_ASSERT_EQUAL_FLOAT(-5, s.min);
    TEST_ASSERT_EQUAL_FLOAT(-5, s.max);
    s.add(-15);
    TEST_ASSERT_EQUAL_FLOAT(-15, s.min);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, -10, s.mean);
}

void test_summary_json(void)
{
    TripPidStat pids[3];
    pids[0].name = "rpm";     pids[0].pid = 0x4807; pids[0].stat.add(800); pids[0].stat.add(3000);
    pids[1].name = "coolant"; pids[1].pid = 0x4300; // без данных — пропускается
    pids[2].name = "oil";     pids[2].pid = 0x5822; pids[2].stat.add(90.5f);

    TripAlertStat alerts[2];
    alerts[0].id = "coolant_hot"; alerts[0].peak = SEV_OK;   alerts[0].raised = 0; alerts[0].peakMetric = 0; // пропускается
    alerts[1].id = "oil_hot";     alerts[1].peak = SEV_WARN; alerts[1].raised = 2; alerts[1].peakMetric = 141.5f;

    TripInfo info = {7, 1234, 120, true};
    char buf[512];
    size_t n = buildTripSummaryJson(buf, sizeof(buf), info, pids, 3, alerts, 2);
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_EQUAL_UINT32(strlen(buf), n);
    TEST_ASSERT_EQUAL_STRING(
        "{\"trip\":7,\"duration_s\":1234,\"samples\":120,\"finished\":true,\"pids\":{"
        "\"rpm\":{\"pid\":\"4807\",\"n\":2,\"min\":800.00,\"max\":3000.00,\"avg\":1900.00},"
        "\"oil\":{\"pid\":\"5822\",\"n\":1,\"min\":90.50,\"max\":90.50,\"avg\":90.50}},"
        "\"alerts\":[{\"id\":\"oil_hot\",\"peak\":\"warn\",\"raised\":2,\"peak_value\":141.50}]}",
        buf);
}

void test_summary_json_too_small_buffer(void)
{
    TripInfo info = {1, 10, 1, false};
    char buf[16];
    TEST_ASSERT_EQUAL_UINT32(0, buildTripSummaryJson(buf, sizeof(buf), info, nullptr, 0, nullptr, 0));
    TEST_ASSERT_EQUAL_UINT32(0, buildTripSummaryJson(nullptr, 0, info, nullptr, 0, nullptr, 0));
}

void test_summary_json_empty(void)
{
    TripInfo info = {1, 0, 0, false};
    char buf[128];
    size_t n = buildTripSummaryJson(buf, sizeof(buf), info, nullptr, 0, nullptr, 0);
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_EQUAL_STRING("{\"trip\":1,\"duration_s\":0,\"samples\":0,\"finished\":false,\"pids\":{},\"alerts\":[]}", buf);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(test_running_stat);
    RUN_TEST(test_running_stat_negative_and_single);
    RUN_TEST(test_summary_json);
    RUN_TEST(test_summary_json_too_small_buffer);
    RUN_TEST(test_summary_json_empty);
    return UNITY_END();
}
