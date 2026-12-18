#include <unity.h>
#include <stdio.h>
#include <string.h>
#include "gauge_core/settings.h"
#include "../../src/data/factory_settings.h"

using namespace gc;

static Settings s;

static bool parse(const char *json) { return parseSettings(json, strlen(json), s); }

// настройки из одной страницы с заданным телом
static bool parsePage(const char *page)
{
    char json[512];
    snprintf(json, sizeof(json), "{\"schemaVersion\":1,\"revision\":5,\"profiles\":[{\"name\":\"A\",\"pages\":[%s]}]}", page);
    return parse(json);
}

void setUp(void) {}
void tearDown(void) {}

void test_factory_settings_parse_to_current_screens(void)
{
    TEST_ASSERT_TRUE(parse(FACTORY_SETTINGS));
    TEST_ASSERT_EQUAL(2, s.profileCount);
    TEST_ASSERT_EQUAL_STRING("DAILY", s.profiles[0].name);
    TEST_ASSERT_EQUAL(4, s.profiles[0].pageCount);
    TEST_ASSERT_EQUAL(8, s.profiles[1].pageCount);

    const Page &p = s.profiles[0].pages[0];
    TEST_ASSERT_EQUAL_HEX16(0x4300, p.paramPids[1]); // порядок опроса
    TEST_ASSERT_EQUAL_HEX16(0x4AB1, p.oledPids[1]);  // порядок на экране
    TEST_ASSERT_EQUAL_HEX16(0x4AB1, p.hideLabels[0]);
    TEST_ASSERT_EQUAL_STRING("LEVEL FUEL ", s.profiles[0].pages[3].label);
    TEST_ASSERT_EQUAL_HEX16(0x0000, s.profiles[0].pages[3].paramPids[1]);
}

void test_minimal_page(void)
{
    TEST_ASSERT_TRUE(parsePage("{\"label\":\"X\",\"pids\":[\"4807\"]}"));
    TEST_ASSERT_EQUAL(5, s.revision);
    TEST_ASSERT_EQUAL_HEX16(0x0000, s.profiles[0].pages[0].oledPids[0]);
}

void test_broken_json(void)
{
    TEST_ASSERT_FALSE(parse(""));
    TEST_ASSERT_FALSE(parse("{\"schemaVersion\":1,\"profiles\":[{"));
    TEST_ASSERT_EQUAL(0, s.profileCount);
}

void test_foreign_version(void)
{
    TEST_ASSERT_FALSE(parse("{\"schemaVersion\":2,\"revision\":1,\"profiles\":[{\"name\":\"A\",\"pages\":[{\"label\":\"X\",\"pids\":[\"4807\"]}]}]}"));
}

void test_rejects_bad_content(void)
{
    TEST_ASSERT_FALSE(parse("{\"schemaVersion\":1,\"profiles\":[]}"));
    TEST_ASSERT_FALSE(parsePage(""));                                                        // нет страниц
    TEST_ASSERT_FALSE(parsePage("{\"label\":\"X\",\"pids\":[]}"));                           // нет PID
    TEST_ASSERT_FALSE(parsePage("{\"label\":\"\",\"pids\":[\"4807\"]}"));                    // пустая подпись
    TEST_ASSERT_FALSE(parsePage("{\"label\":\"0123456789012345678901234567890123\",\"pids\":[\"4807\"]}"));
    TEST_ASSERT_FALSE(parsePage("{\"label\":\"X\",\"pids\":[\"48\"]}"));
    TEST_ASSERT_FALSE(parsePage("{\"label\":\"X\",\"pids\":[\"0000\"]}"));
    TEST_ASSERT_FALSE(parsePage("{\"label\":\"X\",\"pids\":[18439]}"));
    TEST_ASSERT_FALSE(parsePage("{\"label\":\"X\",\"pids\":[\"4807\",\"4807\"]}"));
    TEST_ASSERT_FALSE(parsePage("{\"label\":\"X\",\"pids\":[\"1001\",\"1002\",\"1003\",\"1004\",\"1005\"]}"));
    TEST_ASSERT_FALSE(parsePage("{\"label\":\"X\",\"pids\":[\"4807\",\"4300\"],\"show\":[\"4807\"]}"));
    TEST_ASSERT_FALSE(parsePage("{\"label\":\"X\",\"pids\":[\"4807\",\"4300\"],\"show\":[\"4807\",\"5822\"]}"));
    TEST_ASSERT_FALSE(parsePage("{\"label\":\"X\",\"pids\":[\"4807\"],\"hideLabels\":\"4807\"}"));
}

// слоты значений на приборе общие с тревогами и журналом: страницы не должны занять все
void test_rejects_too_many_distinct_pids(void)
{
    static char json[4096];
    size_t n = snprintf(json, sizeof(json), "{\"schemaVersion\":1,\"profiles\":[{\"name\":\"A\",\"pages\":[");
    for (int pg = 0; pg < 11; pg++) // 44 разных PID
        n += snprintf(json + n, sizeof(json) - n, "%s{\"label\":\"X\",\"pids\":[\"1%02d0\",\"1%02d1\",\"1%02d2\",\"1%02d3\"]}",
                      pg ? "," : "", pg, pg, pg, pg);
    snprintf(json + n, sizeof(json) - n, "]}]}");
    TEST_ASSERT_FALSE(parse(json));
}

// настройки с одной страницей и блоком правок параметров
static bool parseOverrides(const char *pids)
{
    static char json[4096];
    snprintf(json, sizeof(json), "{\"schemaVersion\":1,\"profiles\":[{\"name\":\"A\",\"pages\":[{\"label\":\"X\",\"pids\":[\"4807\"]}]}],\"pids\":{%s}}", pids);
    return parse(json);
}

#define OK_FIELDS "\"label\":\"NEW\",\"units\":\"bar\",\"data_type\":\"unsigned int\",\"multiply\":0.5,\"divide\":10,\"add\":-1,\"decimals\":2"

void test_reads_pid_overrides(void)
{
    TEST_ASSERT_TRUE(parseOverrides("\"1234\":{" OK_FIELDS ",\"description\":\"d\",\"disabled\":false,\"checked\":true}"));
    TEST_ASSERT_EQUAL(1, s.overrideCount);
    const PidOverride &o = s.overrides[0];
    TEST_ASSERT_EQUAL_HEX16(0x1234, o.pid);
    TEST_ASSERT_EQUAL_STRING("NEW", o.label);
    TEST_ASSERT_EQUAL_STRING("bar", o.units);
    TEST_ASSERT_EQUAL_STRING("unsigned int", o.dataType);
    TEST_ASSERT_EQUAL_FLOAT(0.5f, o.multiply);
    TEST_ASSERT_EQUAL_FLOAT(10.0f, o.divide);
    TEST_ASSERT_EQUAL_FLOAT(-1.0f, o.add);
    TEST_ASSERT_EQUAL(2, o.decimals);
}

void test_rejects_bad_overrides(void)
{
    TEST_ASSERT_FALSE(parseOverrides("\"12\":{" OK_FIELDS "}"));
    TEST_ASSERT_FALSE(parseOverrides("\"0000\":{" OK_FIELDS "}"));
    TEST_ASSERT_FALSE(parseOverrides("\"1234\":{\"label\":\"NEW\"}"));
    const char *const base = "\"1234\":{\"label\":\"%s\",\"units\":\"%s\",\"data_type\":\"%s\",\"multiply\":1,\"divide\":%s,\"add\":0,\"decimals\":%s}";
    const char *const bad[][5] = {
        {"", "bar", "unsigned int", "1", "1"}, {"TOOLONG", "bar", "unsigned int", "1", "1"},
        {"A", "01234567890", "unsigned int", "1", "1"}, {"A", "", "float", "1", "1"},
        {"A", "", "unsigned int", "0", "1"}, {"A", "", "unsigned int", "\"1\"", "1"},
        {"A", "", "unsigned int", "1", "7"}, {"A", "", "unsigned int", "1", "-1"}};
    for (auto &b : bad)
    {
        char item[256];
        snprintf(item, sizeof(item), base, b[0], b[1], b[2], b[3], b[4]);
        TEST_ASSERT_FALSE_MESSAGE(parseOverrides(item), item);
    }
}

void test_disabled_override_is_ignored(void)
{
    TEST_ASSERT_TRUE(parseOverrides("\"4300\":{" OK_FIELDS ",\"disabled\":true}"));
    TEST_ASSERT_EQUAL(0, s.overrideCount);
}

void test_rejects_too_many_overrides(void)
{
    static char pids[3800];
    size_t n = 0;
    for (int i = 0; i <= MAX_PID_OVERRIDES; i++)
        n += snprintf(pids + n, sizeof(pids) - n, "%s\"1%03d\":{" OK_FIELDS "}", i ? "," : "", i);
    TEST_ASSERT_FALSE(parseOverrides(pids));
}

static bool parseLog(const char *log)
{
    static char json[1024];
    snprintf(json, sizeof(json), "{\"schemaVersion\":1,\"profiles\":[{\"name\":\"A\",\"pages\":[{\"label\":\"X\",\"pids\":[\"4807\"]}]}],\"log\":%s}", log);
    return parse(json);
}

void test_log_defaults_when_absent_and_matches_factory(void)
{
    TEST_ASSERT_TRUE(parsePage("{\"label\":\"X\",\"pids\":[\"4807\"]}")); // без "log"
    TEST_ASSERT_EQUAL(8, s.log.count);
    TEST_ASSERT_EQUAL_UINT32(1500, s.log.intervalMs);
    LogConfig fromDefaults = s.log;
    TEST_ASSERT_TRUE(parse(FACTORY_SETTINGS)); // в заводском файле то же самое, записанное явно
    TEST_ASSERT_EQUAL_MEMORY(&fromDefaults, &s.log, sizeof(LogConfig));
}

void test_reads_log(void)
{
    TEST_ASSERT_TRUE(parseLog("{\"pids\":[\"4300\",\"5822\"],\"intervalMs\":500}"));
    TEST_ASSERT_EQUAL(2, s.log.count);
    TEST_ASSERT_EQUAL_HEX16(0x5822, s.log.pids[1]);
    TEST_ASSERT_EQUAL_UINT32(500, s.log.intervalMs);
}

void test_rejects_bad_log(void)
{
    TEST_ASSERT_FALSE(parseLog("{\"pids\":[],\"intervalMs\":1000}"));
    TEST_ASSERT_FALSE(parseLog("{\"pids\":[\"4300\",\"4300\"],\"intervalMs\":1000}"));
    TEST_ASSERT_FALSE(parseLog("{\"pids\":[\"0000\"],\"intervalMs\":1000}"));
    TEST_ASSERT_FALSE(parseLog("{\"pids\":[\"4300\"]}"));
    TEST_ASSERT_FALSE(parseLog("{\"pids\":[\"4300\"],\"intervalMs\":199}"));
    TEST_ASSERT_FALSE(parseLog("{\"pids\":[\"4300\"],\"intervalMs\":60001}"));
    TEST_ASSERT_FALSE(parseLog("{\"pids\":[\"4300\"],\"intervalMs\":\"1000\"}"));
    // 9 параметров, 8 максимум
    TEST_ASSERT_FALSE(parseLog("{\"pids\":[\"1001\",\"1002\",\"1003\",\"1004\",\"1005\",\"1006\",\"1007\",\"1008\",\"1009\"],\"intervalMs\":5000}"));
    // 8 параметров нужны 4 запроса и ещё один остаётся тревогам: быстрее 1250 мс не успеть
    const char *eight = "[\"1001\",\"1002\",\"1003\",\"1004\",\"1005\",\"1006\",\"1007\",\"1008\"]";
    char log[200];
    snprintf(log, sizeof(log), "{\"pids\":%s,\"intervalMs\":1249}", eight);
    TEST_ASSERT_FALSE(parseLog(log));
    snprintf(log, sizeof(log), "{\"pids\":%s,\"intervalMs\":1250}", eight);
    TEST_ASSERT_TRUE(parseLog(log));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_factory_settings_parse_to_current_screens);
    RUN_TEST(test_minimal_page);
    RUN_TEST(test_broken_json);
    RUN_TEST(test_foreign_version);
    RUN_TEST(test_rejects_bad_content);
    RUN_TEST(test_rejects_too_many_distinct_pids);
    RUN_TEST(test_reads_pid_overrides);
    RUN_TEST(test_rejects_bad_overrides);
    RUN_TEST(test_rejects_too_many_overrides);
    RUN_TEST(test_disabled_override_is_ignored);
    RUN_TEST(test_log_defaults_when_absent_and_matches_factory);
    RUN_TEST(test_reads_log);
    RUN_TEST(test_rejects_bad_log);
    return UNITY_END();
}
