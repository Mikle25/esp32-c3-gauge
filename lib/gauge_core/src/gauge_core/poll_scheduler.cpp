#include "gauge_core/poll_scheduler.h"

namespace gc
{
const uint8_t PollRequest::kMaxPids;
const size_t PollScheduler::kMaxWatch;
const uint32_t PollScheduler::kNever;

void PollScheduler::begin(uint8_t watchEveryN)
{
    watchEveryN_ = watchEveryN < 1 ? 1 : watchEveryN;
    ticksSinceWatch_ = watchEveryN_; // первый запрос наблюдения не ждёт
    pageGroup_ = 0;
    nWatch_ = 0;
}

bool PollScheduler::addWatch(uint16_t pid, uint32_t periodMs)
{
    if (pid == 0)
        return false;
    for (size_t i = 0; i < nWatch_; i++)
        if (w_[i].pid == pid)
        {
            if (periodMs < w_[i].periodMs)
                w_[i].periodMs = periodMs;
            return true;
        }
    if (nWatch_ >= kMaxWatch)
        return false;
    Watch &w = w_[nWatch_++];
    w.pid = pid;
    w.periodMs = periodMs;
    w.recordMs = 0;
    w.lastOkMs = w.lastReqMs = 0;
    w.everOk = w.everReq = false;
    return true;
}

bool PollScheduler::setRecording(const uint16_t *pids, uint8_t n, uint32_t periodMs)
{
    for (size_t i = 0; i < nWatch_; i++)
        w_[i].recordMs = 0;
    recording_ = n > 0 && periodMs > 0;
    if (!recording_)
        return true;
    bool all = true;
    for (uint8_t k = 0; k < n; k++)
    {
        all = addWatch(pids[k], kNever) && all; // нового PID без записи опрашивать не нужно
        for (size_t i = 0; i < nWatch_; i++)
            if (w_[i].pid == pids[k])
                w_[i].recordMs = periodMs;
    }
    return all;
}

void PollScheduler::resetAll()
{
    for (size_t i = 0; i < nWatch_; i++)
        w_[i].everOk = w_[i].everReq = false;
    ticksSinceWatch_ = watchEveryN_;
    pageGroup_ = 0;
}

void PollScheduler::noteOk(uint16_t pid, uint32_t nowMs)
{
    for (size_t i = 0; i < nWatch_; i++)
        if (w_[i].pid == pid)
        {
            w_[i].lastOkMs = nowMs;
            w_[i].everOk = true;
            return;
        }
}

// Просрочка = сколько мс прошло сверх периода от последнего «касания» (успеха или запроса)
bool PollScheduler::isDue(const Watch &w, uint32_t nowMs, uint32_t *overdue) const
{
    const uint32_t period = effectivePeriod(w);
    if (period == kNever)
        return false;
    if (!w.everOk && !w.everReq)
    {
        *overdue = 0xFFFFFFFFu; // ни разу — самый просроченный
        return true;
    }
    uint32_t ref;
    if (w.everOk && w.everReq)
        ref = ((int32_t)(w.lastOkMs - w.lastReqMs) > 0) ? w.lastOkMs : w.lastReqMs;
    else
        ref = w.everOk ? w.lastOkMs : w.lastReqMs;
    uint32_t age = nowMs - ref;
    if (age < period)
        return false;
    *overdue = age - period;
    return true;
}

bool PollScheduler::next(uint32_t nowMs, const uint16_t *pagePids, uint8_t pageCount, PollRequest *out)
{
    out->count = 0;
    out->watch = false;

    const bool watchAllowed = (pageCount == 0) || (ticksSinceWatch_ >= (recording_ ? 0 : watchEveryN_));
    if (watchAllowed && nWatch_ > 0)
    {
        // выбрать до kMaxPids самых просроченных
        size_t pick[PollRequest::kMaxPids];
        uint32_t pickOver[PollRequest::kMaxPids];
        uint8_t np = 0;
        for (size_t i = 0; i < nWatch_; i++)
        {
            uint32_t over = 0;
            if (!isDue(w_[i], nowMs, &over))
                continue;
            if (np < PollRequest::kMaxPids)
            {
                pick[np] = i;
                pickOver[np] = over;
                np++;
            }
            else
            {
                // заменить наименее просроченного, если этот просрочен сильнее
                uint8_t minK = 0;
                for (uint8_t k = 1; k < np; k++)
                    if (pickOver[k] < pickOver[minK])
                        minK = k;
                if (over > pickOver[minK])
                {
                    pick[minK] = i;
                    pickOver[minK] = over;
                }
            }
        }
        if (np > 0)
        {
            for (uint8_t k = 0; k < np; k++)
            {
                out->pids[out->count++] = w_[pick[k]].pid;
                w_[pick[k]].lastReqMs = nowMs;
                w_[pick[k]].everReq = true;
            }
            out->watch = true;
            ticksSinceWatch_ = 0;
            return true;
        }
    }

    if (pageCount == 0)
        return false;

    const uint8_t groups = (uint8_t)((pageCount + PollRequest::kMaxPids - 1) / PollRequest::kMaxPids);
    if (pageGroup_ >= groups)
        pageGroup_ = 0;
    const uint8_t start = (uint8_t)(pageGroup_ * PollRequest::kMaxPids);
    for (uint8_t g = 0; g < PollRequest::kMaxPids && (uint8_t)(start + g) < pageCount; g++)
        out->pids[out->count++] = pagePids[start + g];
    pageGroup_++;
    if (ticksSinceWatch_ < 255)
        ticksSinceWatch_++;
    return true;
}
} // namespace gc
