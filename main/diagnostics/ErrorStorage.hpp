#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "diagnostics/ErrorCode.hpp"

struct ErrorInfo {
    uint32_t sequence = 0;
    uint32_t firstSeenTick = 0;
    uint32_t lastSeenTick = 0;
    uint32_t occurrences = 0;
    uint32_t context = 0;
    int32_t nativeCode = 0;

    ErrorCode code = ErrorCode::None;
    ErrorDomain domain = ErrorDomain::Application;
    ErrorSeverity severity = ErrorSeverity::Info;
};

class ErrorStorage {
public:
    static constexpr size_t kHistoryCapacity = 32;
    static constexpr size_t kActiveCapacity = 32;

    ErrorStorage() = default;

    ErrorStorage(const ErrorStorage&) = delete;
    ErrorStorage& operator=(const ErrorStorage&) = delete;

    void Report(
        ErrorCode code,
        ErrorDomain domain,
        ErrorSeverity severity,
        int32_t nativeCode = 0,
        uint32_t context = 0,
        uint32_t tick = 0);

    // Non-blocking variant for timing-sensitive code. Returns
    // false and increments the dropped counter if storage is busy.
    bool TryReport(
        ErrorCode code,
        ErrorDomain domain,
        ErrorSeverity severity,
        int32_t nativeCode = 0,
        uint32_t context = 0,
        uint32_t tick = 0);

    void Clear(ErrorCode code);
    void Clear(ErrorCode code, uint32_t context);
    void ClearAll();

    bool IsActive(ErrorCode code) const;
    bool IsActive(ErrorCode code, uint32_t context) const;
    bool HasFatal() const;
    size_t GetActiveCount() const;
    bool GetMostSevere(ErrorInfo& output) const;

    size_t CopyHistory(
        ErrorInfo* output,
        size_t capacity) const;
    size_t CopyActive(
        ErrorInfo* output,
        size_t capacity) const;

    uint32_t GetDroppedCount() const;

private:
    struct ActiveSlot {
        ErrorInfo info{};
        size_t historyIndex = 0;
        bool used = false;
    };

    void Lock() const;
    bool TryLock() const;
    void Unlock() const;

    bool ReportLocked(
        ErrorCode code,
        ErrorDomain domain,
        ErrorSeverity severity,
        int32_t nativeCode,
        uint32_t context,
        uint32_t tick);

    ActiveSlot* FindActive(
        ErrorCode code,
        ErrorDomain domain,
        uint32_t context);
    ActiveSlot* FindFreeActive();
    size_t AppendHistory(const ErrorInfo& info);

    std::array<ErrorInfo, kHistoryCapacity> history_{};
    std::array<ActiveSlot, kActiveCapacity> active_{};

    size_t nextHistory_ = 0;
    size_t historyCount_ = 0;
    uint32_t nextSequence_ = 0;

    mutable std::atomic_flag lock_ = ATOMIC_FLAG_INIT;
    std::atomic<uint32_t> droppedCount_{0};
};
