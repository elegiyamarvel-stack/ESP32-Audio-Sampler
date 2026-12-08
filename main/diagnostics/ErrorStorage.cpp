#include "diagnostics/ErrorStorage.hpp"

#include <algorithm>
#include <limits>

namespace {

bool IsValidErrorCode(ErrorCode code)
{
    return code != ErrorCode::None;
}

}

void ErrorStorage::Lock() const
{
    while (lock_.test_and_set(
        std::memory_order_acquire)) {
    }
}

bool ErrorStorage::TryLock() const
{
    return !lock_.test_and_set(
        std::memory_order_acquire);
}

void ErrorStorage::Unlock() const
{
    lock_.clear(std::memory_order_release);
}

void ErrorStorage::Report(
    ErrorCode code,
    ErrorDomain domain,
    ErrorSeverity severity,
    int32_t nativeCode,
    uint32_t context,
    uint32_t tick)
{
    if (!IsValidErrorCode(code)) {
        return;
    }

    Lock();
    ReportLocked(
        code,
        domain,
        severity,
        nativeCode,
        context,
        tick);
    Unlock();
}

bool ErrorStorage::TryReport(
    ErrorCode code,
    ErrorDomain domain,
    ErrorSeverity severity,
    int32_t nativeCode,
    uint32_t context,
    uint32_t tick)
{
    if (!IsValidErrorCode(code)) {
        return false;
    }

    if (!TryLock()) {
        droppedCount_.fetch_add(
            1,
            std::memory_order_relaxed);
        return false;
    }

    const bool stored = ReportLocked(
        code,
        domain,
        severity,
        nativeCode,
        context,
        tick);
    Unlock();
    return stored;
}

bool ErrorStorage::ReportLocked(
    ErrorCode code,
    ErrorDomain domain,
    ErrorSeverity severity,
    int32_t nativeCode,
    uint32_t context,
    uint32_t tick)
{
    ActiveSlot* slot =
        FindActive(code, domain, context);

    if (slot) {
        slot->info.lastSeenTick = tick;
        slot->info.nativeCode = nativeCode;
        slot->info.severity = std::max(
            slot->info.severity,
            severity);

        if (slot->info.occurrences !=
            std::numeric_limits<uint32_t>::max()) {
            ++slot->info.occurrences;
        }

        ErrorInfo& history =
            history_[slot->historyIndex];

        if (history.sequence ==
            slot->info.sequence) {
            history = slot->info;
            return true;
        }

        slot->info.sequence = ++nextSequence_;
        slot->historyIndex =
            AppendHistory(slot->info);
        return true;
    }

    ErrorInfo info{};
    info.sequence = ++nextSequence_;
    info.firstSeenTick = tick;
    info.lastSeenTick = tick;
    info.occurrences = 1;
    info.context = context;
    info.nativeCode = nativeCode;
    info.code = code;
    info.domain = domain;
    info.severity = severity;

    const size_t historyIndex =
        AppendHistory(info);
    slot = FindFreeActive();

    if (!slot) {
        droppedCount_.fetch_add(
            1,
            std::memory_order_relaxed);
        return false;
    }

    slot->info = info;
    slot->historyIndex = historyIndex;
    slot->used = true;
    return true;
}

ErrorStorage::ActiveSlot* ErrorStorage::FindActive(
    ErrorCode code,
    ErrorDomain domain,
    uint32_t context)
{
    for (ActiveSlot& slot : active_) {
        if (slot.used &&
            slot.info.code == code &&
            slot.info.domain == domain &&
            slot.info.context == context) {
            return &slot;
        }
    }

    return nullptr;
}

ErrorStorage::ActiveSlot* ErrorStorage::FindFreeActive()
{
    for (ActiveSlot& slot : active_) {
        if (!slot.used) {
            return &slot;
        }
    }

    return nullptr;
}

size_t ErrorStorage::AppendHistory(
    const ErrorInfo& info)
{
    const size_t index = nextHistory_;
    history_[index] = info;
    nextHistory_ =
        (nextHistory_ + 1U) % history_.size();

    if (historyCount_ < history_.size()) {
        ++historyCount_;
    }

    return index;
}

void ErrorStorage::Clear(ErrorCode code)
{
    Lock();

    for (ActiveSlot& slot : active_) {
        if (slot.used && slot.info.code == code) {
            slot.used = false;
        }
    }

    Unlock();
}

void ErrorStorage::Clear(
    ErrorCode code,
    uint32_t context)
{
    Lock();

    for (ActiveSlot& slot : active_) {
        if (slot.used &&
            slot.info.code == code &&
            slot.info.context == context) {
            slot.used = false;
        }
    }

    Unlock();
}

void ErrorStorage::ClearAll()
{
    Lock();

    for (ActiveSlot& slot : active_) {
        slot.used = false;
    }

    Unlock();
}

bool ErrorStorage::IsActive(ErrorCode code) const
{
    Lock();

    bool found = false;

    for (const ActiveSlot& slot : active_) {
        if (slot.used && slot.info.code == code) {
            found = true;
            break;
        }
    }

    Unlock();
    return found;
}

bool ErrorStorage::IsActive(
    ErrorCode code,
    uint32_t context) const
{
    Lock();

    bool found = false;

    for (const ActiveSlot& slot : active_) {
        if (slot.used &&
            slot.info.code == code &&
            slot.info.context == context) {
            found = true;
            break;
        }
    }

    Unlock();
    return found;
}

bool ErrorStorage::HasFatal() const
{
    Lock();

    bool found = false;

    for (const ActiveSlot& slot : active_) {
        if (slot.used &&
            slot.info.severity ==
                ErrorSeverity::Fatal) {
            found = true;
            break;
        }
    }

    Unlock();
    return found;
}

size_t ErrorStorage::GetActiveCount() const
{
    Lock();

    size_t count = 0;

    for (const ActiveSlot& slot : active_) {
        if (slot.used) {
            ++count;
        }
    }

    Unlock();
    return count;
}

bool ErrorStorage::GetMostSevere(
    ErrorInfo& output) const
{
    Lock();

    const ActiveSlot* selected = nullptr;

    for (const ActiveSlot& slot : active_) {
        if (!slot.used) {
            continue;
        }

        if (!selected ||
            slot.info.severity >
                selected->info.severity ||
            (slot.info.severity ==
                 selected->info.severity &&
             slot.info.lastSeenTick >
                 selected->info.lastSeenTick)) {
            selected = &slot;
        }
    }

    if (selected) {
        output = selected->info;
    }

    Unlock();
    return selected != nullptr;
}

size_t ErrorStorage::CopyHistory(
    ErrorInfo* output,
    size_t capacity) const
{
    if (!output || capacity == 0) {
        return 0;
    }

    Lock();

    const size_t count =
        std::min(capacity, historyCount_);
    const size_t oldest =
        historyCount_ == history_.size()
            ? nextHistory_
            : 0;

    for (size_t i = 0; i < count; ++i) {
        output[i] = history_[
            (oldest + i) % history_.size()];
    }

    Unlock();
    return count;
}

size_t ErrorStorage::CopyActive(
    ErrorInfo* output,
    size_t capacity) const
{
    if (!output || capacity == 0) {
        return 0;
    }

    Lock();

    size_t count = 0;

    for (const ActiveSlot& slot : active_) {
        if (!slot.used) {
            continue;
        }

        if (count == capacity) {
            break;
        }

        output[count++] = slot.info;
    }

    Unlock();
    return count;
}

uint32_t ErrorStorage::GetDroppedCount() const
{
    return droppedCount_.load(
        std::memory_order_relaxed);
}
