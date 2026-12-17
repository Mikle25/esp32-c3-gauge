#include <math.h>
#include <string.h>
#include <unity.h>
#include "gauge_core/health_engine.h"

using namespace gc;

void setUp(void) {}
void tearDown(void) {}

// ---- фейковый источник значений ----
struct Fake
{
    uint16_t pid;
    float v;
    uint32_t age;
    bool present;
};
static Fake fakes[8];
static size_t nFakes = 0;

static void clearFakes() { nFakes = 0; }
static void setPid(uint16_t pid, float v, uint32_t age = 0)
{
    for (size_t i = 0; i < nFakes; i++)
        if (fakes[i].pid == pid)
        {
            fakes[i].v = v;
            fakes[i].age = age;
            fakes[i].present = true;
            return;
        }
    fakes[nFakes++] = Fake{pid, v, age, true};
}
static void dropPid(uint16_t pid)
{
    for (size_t i = 0; i < nFakes; i++)
        if (fakes[i].pid == pid)
            fakes[i].present = false;
}
static bool getFake(uint16_t pid, float *v, uint32_t *age, void *)
{
    for (size_t i = 0; i < nFakes; i++)
        if (fakes[i].pid == pid && fakes[i].present)
        {
            *v = fakes[i].v;
            *age = fakes[i].age;
            return true;
        }
    return false;
}

// ---- правила ----
static const uint16_t P_COOL = 0x4300, P_BATT = 0x586A, P_RPM = 0x4807, P_MIX = 0x4A9D, P_A = 0x1001, P_B = 0x1002;

static const HealthRule RULES[] = {
    // 0: охлаждающая жидкость, выше порога
    {"coolant_hot", "COOLANT HOT", "check coolant", RULE_ABOVE, P_COOL, 0, 0, 110, 118, 3, 5000, 5000, 2000, 6000, 0, 0, true},
    // 1: напряжение бортсети, ниже порога, только при работающем двигателе
    {"batt_low", "BATT LOW", "check alternator", RULE_BELOW, P_BATT, 0, 0, 12.0f, 11.5f, 0.2f, 5000, 5000, 5000, 20000, P_RPM, 800, true},
    // 2: коррекция смеси, отклонение от 1.0
    {"mix_dev", "FUEL TRIM", "mixture", RULE_ABS_DEV, P_MIX, 0, 1.0f, 0.10f, 0.20f, 0.02f, 3000, 3000, 5000, 20000, 0, 0, true},
    // 3: расхождение двух PID
    {"diff", "DIFF", "pressure diff", RULE_ABS_DIFF, P_A, P_B, 0, 1.0f, 2.0f, 0.2f, 2000, 2000, 1000, 5000, 0, 0, true},
    // 4: выключенное правило
    {"off", "OFF", "off", RULE_ABOVE, P_COOL, 0, 0, 1, 2, 0, 0, 0, 1000, 5000, 0, 0, false},
};

static HealthEngine eng;
static void init()
{
    clearFakes();
    eng.begin(RULES, sizeof(RULES) / sizeof(RULES[0]), getFake, nullptr);
}

void test_warn_needs_hold_time(void)
{
    init();
    setPid(P_COOL, 100);
    eng.update(0);
    TEST_ASSERT_EQUAL_INT(SEV_OK, eng.severity(0));

    setPid(P_COOL, 112);
    eng.update(1000);
    eng.update(5999);
    TEST_ASSERT_EQUAL_INT(SEV_OK, eng.severity(0)); // ещё не 5 секунд
    eng.update(6000);
    TEST_ASSERT_EQUAL_INT(SEV_WARN, eng.severity(0));
    TEST_ASSERT_EQUAL_UINT16(1, eng.raisedCount(0));
}

void test_short_spike_does_not_raise(void)
{
    init();
    setPid(P_COOL, 100);
    eng.update(0);
    setPid(P_COOL, 125);
    eng.update(1000);
    eng.update(3000);
    setPid(P_COOL, 100);
    eng.update(3500);
    eng.update(10000);
    TEST_ASSERT_EQUAL_INT(SEV_OK, eng.severity(0));
    TEST_ASSERT_EQUAL_UINT32(0, eng.eventSeq());
}

void test_hysteresis_keeps_level_then_clears(void)
{
    init();
    setPid(P_COOL, 112);
    eng.update(0);
    eng.update(5000);
    TEST_ASSERT_EQUAL_INT(SEV_WARN, eng.severity(0));

    setPid(P_COOL, 108); // ниже порога 110, но в зоне гистерезиса (>= 107) — уровень держится
    eng.update(6000);
    eng.update(20000);
    TEST_ASSERT_EQUAL_INT(SEV_WARN, eng.severity(0));

    setPid(P_COOL, 106); // вышла из зоны
    eng.update(21000);
    eng.update(25999);
    TEST_ASSERT_EQUAL_INT(SEV_WARN, eng.severity(0)); // clearMs=5000 ещё не прошло
    eng.update(26000);
    TEST_ASSERT_EQUAL_INT(SEV_OK, eng.severity(0));
}

void test_escalation_warn_to_crit_and_back(void)
{
    init();
    setPid(P_COOL, 112);
    eng.update(0);
    eng.update(5000);
    TEST_ASSERT_EQUAL_INT(SEV_WARN, eng.severity(0));

    setPid(P_COOL, 120);
    eng.update(6000);
    eng.update(10999);
    TEST_ASSERT_EQUAL_INT(SEV_WARN, eng.severity(0));
    eng.update(11000);
    TEST_ASSERT_EQUAL_INT(SEV_CRIT, eng.severity(0));
    TEST_ASSERT_EQUAL_INT(SEV_CRIT, eng.worst());

    setPid(P_COOL, 112); // CRIT -> WARN (выше 118-3? нет: 112 < 115 — выходит из CRIT)
    eng.update(12000);
    eng.update(17000);
    TEST_ASSERT_EQUAL_INT(SEV_WARN, eng.severity(0));
    TEST_ASSERT_EQUAL_UINT16(2, eng.raisedCount(0)); // OK->WARN, WARN->CRIT
    TEST_ASSERT_EQUAL_INT(SEV_CRIT, eng.peak(0));
}

void test_below_rule_and_gate(void)
{
    init();
    // двигатель стоит: низкое напряжение — не тревога (условие не выполнено)
    setPid(P_RPM, 0);
    setPid(P_BATT, 10.5f);
    eng.update(0);
    eng.update(10000);
    TEST_ASSERT_EQUAL_INT(SEV_OK, eng.severity(1));

    setPid(P_RPM, 2000);
    setPid(P_BATT, 11.9f);
    eng.update(11000);
    eng.update(16000);
    TEST_ASSERT_EQUAL_INT(SEV_WARN, eng.severity(1));

    setPid(P_BATT, 11.4f);
    eng.update(17000);
    eng.update(22000);
    TEST_ASSERT_EQUAL_INT(SEV_CRIT, eng.severity(1));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 11.4f, eng.peakMetric(1));
}

void test_abs_dev_both_directions(void)
{
    init();
    setPid(P_MIX, 1.12f);
    eng.update(0);
    eng.update(3000);
    TEST_ASSERT_EQUAL_INT(SEV_WARN, eng.severity(2));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.12f, eng.metric(2));

    setPid(P_MIX, 0.75f); // |0.75-1| = 0.25 >= 0.20
    eng.update(4000);
    eng.update(7000);
    TEST_ASSERT_EQUAL_INT(SEV_CRIT, eng.severity(2));
}

void test_abs_diff_needs_both_inputs(void)
{
    init();
    setPid(P_A, 5.0f);
    eng.update(0);
    eng.update(10000);
    TEST_ASSERT_EQUAL_INT(SEV_OK, eng.severity(3)); // pidB нет — нечего сравнивать
    TEST_ASSERT_TRUE(eng.stale(3));

    setPid(P_B, 3.5f); // diff 1.5 >= 1.0
    eng.update(11000);
    eng.update(13000);
    TEST_ASSERT_EQUAL_INT(SEV_WARN, eng.severity(3));
}

void test_stale_data_clears_only_after_stale_timeout(void)
{
    init();
    setPid(P_COOL, 120);
    eng.update(0);
    eng.update(5000);
    TEST_ASSERT_EQUAL_INT(SEV_CRIT, eng.severity(0));

    dropPid(P_COOL); // связь пропала
    eng.update(6000);
    eng.update(6000 + HealthEngine::kStaleClearMs - 1);
    TEST_ASSERT_EQUAL_INT(SEV_CRIT, eng.severity(0)); // тревога ещё держится
    eng.update(6000 + HealthEngine::kStaleClearMs);
    TEST_ASSERT_EQUAL_INT(SEV_OK, eng.severity(0));
}

void test_old_value_counts_as_stale(void)
{
    init();
    setPid(P_COOL, 120, 7000); // maxAge=6000
    eng.update(0);
    eng.update(10000);
    TEST_ASSERT_EQUAL_INT(SEV_OK, eng.severity(0));
    TEST_ASSERT_TRUE(eng.stale(0));
}

void test_disabled_rule_never_fires(void)
{
    init();
    setPid(P_COOL, 500);
    eng.update(0);
    eng.update(100000);
    TEST_ASSERT_EQUAL_INT(SEV_OK, eng.severity(4));
}

void test_active_alerts_sorted_crit_first_then_newest(void)
{
    init();
    setPid(P_COOL, 112);            // WARN у правила 0
    setPid(P_RPM, 2000);
    setPid(P_BATT, 11.0f);          // CRIT у правила 1
    setPid(P_MIX, 1.12f);           // WARN у правила 2
    eng.update(0);
    eng.update(5000);               // 0: WARN, 1: CRIT, 2: WARN (3000 мс)
    ActiveAlert a[4];
    size_t n = eng.activeAlerts(a, 4);
    TEST_ASSERT_EQUAL_UINT32(3, n);
    TEST_ASSERT_EQUAL_UINT8(1, a[0].rule);   // CRIT первым
    TEST_ASSERT_EQUAL_INT(SEV_CRIT, a[0].sev);
    TEST_ASSERT_EQUAL_INT(SEV_WARN, a[1].sev);
    TEST_ASSERT_EQUAL_INT(SEV_WARN, a[2].sev);
}

void test_event_log_ring(void)
{
    init();
    // 20 переключений: OK->WARN->OK ...
    uint32_t t = 0;
    for (int i = 0; i < 10; i++)
    {
        setPid(P_COOL, 112);
        eng.update(t);
        t += 5000;
        eng.update(t); // WARN
        setPid(P_COOL, 100);
        t += 1000;
        eng.update(t);
        t += 5000;
        eng.update(t); // OK
        t += 1000;
    }
    TEST_ASSERT_EQUAL_UINT32(20, eng.eventSeq());
    HealthEvent e;
    TEST_ASSERT_FALSE(eng.eventAt(0, &e));  // давно вытеснено (ёмкость 16)
    TEST_ASSERT_FALSE(eng.eventAt(3, &e));
    TEST_ASSERT_TRUE(eng.eventAt(4, &e));
    TEST_ASSERT_TRUE(eng.eventAt(19, &e));
    TEST_ASSERT_EQUAL_INT(SEV_OK, e.to);    // последнее событие — возврат в норму
    TEST_ASSERT_EQUAL_INT(SEV_WARN, e.from);
    TEST_ASSERT_FALSE(eng.eventAt(20, &e)); // будущего нет
}

void test_reset_stats(void)
{
    init();
    setPid(P_COOL, 125);
    eng.update(0);
    eng.update(5000);
    TEST_ASSERT_EQUAL_INT(SEV_CRIT, eng.peak(0));
    setPid(P_COOL, 90);
    eng.update(6000);
    eng.update(11000);
    TEST_ASSERT_EQUAL_INT(SEV_OK, eng.severity(0));
    eng.resetStats();
    TEST_ASSERT_EQUAL_INT(SEV_OK, eng.peak(0));
    TEST_ASSERT_EQUAL_UINT16(0, eng.raisedCount(0));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(test_warn_needs_hold_time);
    RUN_TEST(test_short_spike_does_not_raise);
    RUN_TEST(test_hysteresis_keeps_level_then_clears);
    RUN_TEST(test_escalation_warn_to_crit_and_back);
    RUN_TEST(test_below_rule_and_gate);
    RUN_TEST(test_abs_dev_both_directions);
    RUN_TEST(test_abs_diff_needs_both_inputs);
    RUN_TEST(test_stale_data_clears_only_after_stale_timeout);
    RUN_TEST(test_old_value_counts_as_stale);
    RUN_TEST(test_disabled_rule_never_fires);
    RUN_TEST(test_active_alerts_sorted_crit_first_then_newest);
    RUN_TEST(test_event_log_ring);
    RUN_TEST(test_reset_stats);
    return UNITY_END();
}
