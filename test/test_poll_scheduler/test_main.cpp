#include <unity.h>
#include "gauge_core/poll_scheduler.h"

using namespace gc;

void setUp(void) {}
void tearDown(void) {}

static const uint16_t PAGE3[] = {0x4807, 0x4300, 0x5822};
static const uint16_t PAGE4[] = {0x4807, 0x4300, 0x5822, 0x4AB1};

void test_page_groups_round_robin(void)
{
    PollScheduler s;
    s.begin(3);
    PollRequest r;
    TEST_ASSERT_TRUE(s.next(0, PAGE3, 3, &r));
    TEST_ASSERT_FALSE(r.watch);
    TEST_ASSERT_EQUAL_UINT8(2, r.count);
    TEST_ASSERT_EQUAL_UINT16(0x4807, r.pids[0]);
    TEST_ASSERT_EQUAL_UINT16(0x4300, r.pids[1]);

    TEST_ASSERT_TRUE(s.next(100, PAGE3, 3, &r));
    TEST_ASSERT_EQUAL_UINT8(1, r.count);
    TEST_ASSERT_EQUAL_UINT16(0x5822, r.pids[0]);

    TEST_ASSERT_TRUE(s.next(200, PAGE3, 3, &r)); // по кругу
    TEST_ASSERT_EQUAL_UINT16(0x4807, r.pids[0]);
}

void test_resetPage_restarts_from_first_group(void)
{
    PollScheduler s;
    s.begin(3);
    PollRequest r;
    s.next(0, PAGE4, 4, &r);
    s.resetPage();
    s.next(100, PAGE4, 4, &r);
    TEST_ASSERT_EQUAL_UINT16(0x4807, r.pids[0]);
}

void test_nothing_to_poll(void)
{
    PollScheduler s;
    s.begin(3);
    PollRequest r;
    TEST_ASSERT_FALSE(s.next(0, nullptr, 0, &r));
}

void test_watch_goes_first_then_page_gets_three_slots(void)
{
    PollScheduler s;
    s.begin(3);
    TEST_ASSERT_TRUE(s.addWatch(0x4201, 100));
    PollRequest r;

    TEST_ASSERT_TRUE(s.next(0, PAGE3, 3, &r)); // сразу — ещё ни разу не опрашивали
    TEST_ASSERT_TRUE(r.watch);
    TEST_ASSERT_EQUAL_UINT16(0x4201, r.pids[0]);

    // дальше три такта страницы, даже если наблюдение уже просрочено
    for (uint32_t t = 100; t <= 300; t += 100)
    {
        TEST_ASSERT_TRUE(s.next(t, PAGE3, 3, &r));
        TEST_ASSERT_FALSE(r.watch);
    }
    TEST_ASSERT_TRUE(s.next(400, PAGE3, 3, &r));
    TEST_ASSERT_TRUE(r.watch);
}

void test_watch_not_requested_while_fresh(void)
{
    PollScheduler s;
    s.begin(1); // наблюдение разрешено на каждом такте — проверяем только свежесть
    s.addWatch(0x4300, 1000);
    s.noteOk(0x4300, 0); // значение пришло со страницы
    PollRequest r;
    TEST_ASSERT_TRUE(s.next(500, PAGE3, 3, &r));
    TEST_ASSERT_FALSE(r.watch);
    s.noteOk(0x4300, 900);
    TEST_ASSERT_TRUE(s.next(1500, PAGE3, 3, &r)); // с 900 прошло 600 < 1000
    TEST_ASSERT_FALSE(r.watch);
    TEST_ASSERT_TRUE(s.next(1900, PAGE3, 3, &r)); // 1000 прошло
    TEST_ASSERT_TRUE(r.watch);
}

void test_failing_pid_is_retried_only_at_its_period(void)
{
    PollScheduler s;
    s.begin(1);
    s.addWatch(0x5822, 2000);
    PollRequest r;
    TEST_ASSERT_TRUE(s.next(0, nullptr, 0, &r));   // первый запрос
    TEST_ASSERT_TRUE(r.watch);
    // ответа нет (noteOk не вызывается) — повтор не раньше периода
    TEST_ASSERT_FALSE(s.next(500, nullptr, 0, &r));
    TEST_ASSERT_FALSE(s.next(1999, nullptr, 0, &r));
    TEST_ASSERT_TRUE(s.next(2000, nullptr, 0, &r));
}

void test_two_due_pids_share_one_request_most_overdue_first(void)
{
    PollScheduler s;
    s.begin(1);
    s.addWatch(0xA001, 1000);
    s.addWatch(0xA002, 1000);
    s.addWatch(0xA003, 1000);
    s.noteOk(0xA001, 0);
    s.noteOk(0xA002, 500);
    s.noteOk(0xA003, 200);
    PollRequest r;
    TEST_ASSERT_TRUE(s.next(2000, nullptr, 0, &r)); // просрочки: A001 1000, A002 500, A003 800
    TEST_ASSERT_EQUAL_UINT8(2, r.count);
    bool has1 = false, has3 = false;
    for (uint8_t i = 0; i < r.count; i++)
    {
        if (r.pids[i] == 0xA001) has1 = true;
        if (r.pids[i] == 0xA003) has3 = true;
    }
    TEST_ASSERT_TRUE(has1 && has3);
    // A002 дождётся следующего запроса
    TEST_ASSERT_TRUE(s.next(2100, nullptr, 0, &r));
    TEST_ASSERT_EQUAL_UINT8(1, r.count);
    TEST_ASSERT_EQUAL_UINT16(0xA002, r.pids[0]);
}

void test_add_watch_keeps_shorter_period_and_limits(void)
{
    PollScheduler s;
    s.begin(3);
    TEST_ASSERT_TRUE(s.addWatch(0x4300, 5000));
    TEST_ASSERT_TRUE(s.addWatch(0x4300, 2000));
    TEST_ASSERT_TRUE(s.addWatch(0x4300, 9000));
    TEST_ASSERT_EQUAL_UINT32(1, s.watchCount());
    TEST_ASSERT_EQUAL_UINT32(2000, s.watchPeriod(0));
    TEST_ASSERT_FALSE(s.addWatch(0, 1000)); // pid 0 — не PID

    for (uint16_t p = 1; p < PollScheduler::kMaxWatch; p++)
        TEST_ASSERT_TRUE(s.addWatch((uint16_t)(0x6000 + p), 1000));
    TEST_ASSERT_EQUAL_UINT32(PollScheduler::kMaxWatch, s.watchCount());
    TEST_ASSERT_FALSE(s.addWatch(0x7000, 1000)); // переполнение
}

void test_resetAll_makes_everything_due_again(void)
{
    PollScheduler s;
    s.begin(3);
    s.addWatch(0x4201, 600000);
    PollRequest r;
    s.next(0, PAGE3, 3, &r);
    s.noteOk(0x4201, 10);
    TEST_ASSERT_TRUE(s.next(100, PAGE3, 3, &r));
    TEST_ASSERT_FALSE(r.watch);

    s.resetAll(); // переподключились к адаптеру
    TEST_ASSERT_TRUE(s.next(200, PAGE3, 3, &r));
    TEST_ASSERT_TRUE(r.watch);
}

void test_recording_polls_listed_pids_at_their_period_and_stops(void)
{
    PollScheduler s;
    s.begin(3);
    s.addWatch(0x4300, 5000); // уже в наблюдении: запись ускоряет, но не отнимает
    const uint16_t rec[] = {0x4300, 0x4A9D, 0x5807};
    PollRequest r;

    TEST_ASSERT_TRUE(s.setRecording(rec, 3, 1000));
    TEST_ASSERT_EQUAL_UINT32(3, s.watchCount());
    TEST_ASSERT_TRUE(s.next(0, PAGE3, 3, &r));
    TEST_ASSERT_TRUE(r.watch); // просроченное наблюдение идёт сразу, без очереди страниц
    for (uint8_t i = 0; i < 3; i++)
        s.noteOk(rec[i], 0);
    s.next(100, PAGE3, 3, &r);
    TEST_ASSERT_FALSE(r.watch); // записанные только что получены: страница занимает канал
    s.next(900, PAGE3, 3, &r);
    TEST_ASSERT_FALSE(r.watch);
    TEST_ASSERT_TRUE(s.next(1000, PAGE3, 3, &r));
    TEST_ASSERT_TRUE(r.watch); // период 1000 мс прошёл

    TEST_ASSERT_TRUE(s.setRecording(nullptr, 0, 0)); // конец записи
    for (uint8_t i = 0; i < 3; i++)
        s.noteOk(rec[i], 2000);
    for (uint32_t t = 2100; t < 4100; t += 100) // 4300 снова раз в 5 с, остальные не опрашиваются
    {
        s.next(t, PAGE3, 3, &r);
        TEST_ASSERT_FALSE(r.watch);
    }
}

void test_record_only_pid_is_not_polled_after_reconnect_without_recording(void)
{
    PollScheduler s;
    s.begin(3);
    const uint16_t rec[] = {0x4A9D};
    PollRequest r;
    s.setRecording(rec, 1, 1000);
    s.setRecording(nullptr, 0, 0);
    s.resetAll();
    TEST_ASSERT_TRUE(s.next(0, PAGE3, 3, &r));
    TEST_ASSERT_FALSE(r.watch);
}

// Канал загружен записью почти полностью: PID с редким периодом (тревоги) всё равно опрашиваются вовремя
void test_recording_does_not_starve_slow_watch(void)
{
    PollScheduler s;
    s.begin(3);
    s.addWatch(0x586F, 5000); // как правило здоровья
    const uint16_t rec[] = {0x4807, 0x4AB1, 0x4300, 0x5822, 0x4650, 0x586A, 0x4A9D, 0x5807};
    s.setRecording(rec, 8, 1500);
    PollRequest r;
    uint32_t lastSeen = 0, worstGap = 0;
    for (uint32_t t = 0; t < 120000; t += 250) // один запрос в 250 мс, ответ приходит сразу
    {
        if (!s.next(t, PAGE3, 3, &r))
            continue;
        for (uint8_t i = 0; i < r.count; i++)
        {
            s.noteOk(r.pids[i], t + 250);
            if (r.pids[i] == 0x586F)
            {
                if (t - lastSeen > worstGap)
                    worstGap = t - lastSeen;
                lastSeen = t;
            }
        }
    }
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(8000, worstGap); // период 5 с + запас, а не «никогда»
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(test_page_groups_round_robin);
    RUN_TEST(test_resetPage_restarts_from_first_group);
    RUN_TEST(test_nothing_to_poll);
    RUN_TEST(test_watch_goes_first_then_page_gets_three_slots);
    RUN_TEST(test_watch_not_requested_while_fresh);
    RUN_TEST(test_failing_pid_is_retried_only_at_its_period);
    RUN_TEST(test_two_due_pids_share_one_request_most_overdue_first);
    RUN_TEST(test_add_watch_keeps_shorter_period_and_limits);
    RUN_TEST(test_resetAll_makes_everything_due_again);
    RUN_TEST(test_recording_polls_listed_pids_at_their_period_and_stops);
    RUN_TEST(test_record_only_pid_is_not_polled_after_reconnect_without_recording);
    RUN_TEST(test_recording_does_not_starve_slow_watch);
    return UNITY_END();
}
