#pragma once
#include <stddef.h>
#include <stdint.h>

namespace gc
{
// Планировщик опроса PID.
//
//  - Страница: PID текущей страницы опрашиваются по кругу группами (быстро, как раньше).
//  - Список наблюдения: PID с собственным периодом (для монитора здоровья и логирования поездки),
//    опрашиваются независимо от того, какая страница открыта. Если PID уже обновляется со страницы,
//    лишний запрос не отправляется.
//  - Наблюдение не вытесняет страницу: не чаще одного запроса наблюдения на watchEveryN тактов.
struct PollRequest
{
    static const uint8_t kMaxPids = 2;
    uint16_t pids[kMaxPids];
    uint8_t count;
    bool watch; // true — запрос из списка наблюдения
};

class PollScheduler
{
public:
    static const size_t kMaxWatch = 32;
    static const uint32_t kNever = 0xFFFFFFFFu;

    PollScheduler() : nWatch_(0), watchEveryN_(3), ticksSinceWatch_(3), pageGroup_(0) {}

    // watchEveryN: на каждые N-1 запросов страницы допускается 1 запрос наблюдения (минимум 1)
    void begin(uint8_t watchEveryN);

    // Добавить PID в наблюдение. Если уже есть — берётся меньший период. false — список заполнен.
    bool addWatch(uint16_t pid, uint32_t periodMs);
    size_t watchCount() const { return nWatch_; }
    uint16_t watchPid(size_t i) const { return w_[i].pid; }
    uint32_t watchPeriod(size_t i) const { return w_[i].periodMs; }

    // Запись журнала: перечисленные PID опрашиваются с периодом periodMs (даже если их нет в наблюдении),
    // а страница получает запрос, только когда ничего из наблюдения не просрочено. n == 0 или periodMs == 0 — запись окончена.
    // false — список наблюдения заполнен, часть PID не добавилась.
    bool setRecording(const uint16_t *pids, uint8_t n, uint32_t periodMs);

    // Новая страница/профиль: опрос страницы с начала
    void resetPage() { pageGroup_ = 0; }
    // Новое подключение: всё наблюдение «просрочено», первым же тактом опрашивается
    void resetAll();

    // PID успешно получен (вызывать для каждого значения, любого источника)
    void noteOk(uint16_t pid, uint32_t nowMs);

    // Следующий запрос или false (нечего опрашивать). pagePids — PID страницы (без нулей).
    bool next(uint32_t nowMs, const uint16_t *pagePids, uint8_t pageCount, PollRequest *out);

private:
    struct Watch
    {
        uint16_t pid;
        uint32_t periodMs;
        uint32_t recordMs;  // период на время записи, 0 — не записывается
        uint32_t lastOkMs;  // kNever — ещё не получали
        uint32_t lastReqMs; // kNever — ещё не запрашивали
        bool everOk;
        bool everReq;
    };

    static uint32_t effectivePeriod(const Watch &w)
    {
        return (w.recordMs != 0 && w.recordMs < w.periodMs) ? w.recordMs : w.periodMs;
    }
    bool isDue(const Watch &w, uint32_t nowMs, uint32_t *overdue) const;

    Watch w_[kMaxWatch];
    size_t nWatch_;
    uint8_t watchEveryN_;
    uint8_t ticksSinceWatch_;
    uint8_t pageGroup_;
    bool recording_ = false;
};
} // namespace gc
