#include <array>
#include <cassert>
#include <cstdint>
#include <thread>
#include <vector>

#include "diagnostics/ErrorStorage.hpp"
#include "diagnostics/SystemStatus.hpp"

static void TestReportAndClear()
{
    ErrorStorage storage;

    storage.Report(
        ErrorCode::SdMountFailed,
        ErrorDomain::Storage,
        ErrorSeverity::Recoverable,
        -1,
        0,
        10);

    assert(storage.IsActive(
        ErrorCode::SdMountFailed));
    assert(!storage.HasFatal());

    std::array<ErrorInfo, 4> active{};
    assert(storage.CopyActive(
        active.data(), active.size()) == 1);
    assert(active[0].firstSeenTick == 10);
    assert(active[0].lastSeenTick == 10);
    assert(active[0].occurrences == 1);
    assert(active[0].nativeCode == -1);

    storage.Clear(ErrorCode::SdMountFailed);
    assert(!storage.IsActive(
        ErrorCode::SdMountFailed));

    std::array<ErrorInfo, 4> history{};
    assert(storage.CopyHistory(
        history.data(), history.size()) == 1);
    assert(history[0].code ==
        ErrorCode::SdMountFailed);
}

static void TestDeduplicationAndSeverity()
{
    ErrorStorage storage;

    storage.Report(
        ErrorCode::InputScanFailed,
        ErrorDomain::Input,
        ErrorSeverity::Warning,
        1,
        0x27,
        100);
    storage.Report(
        ErrorCode::InputScanFailed,
        ErrorDomain::Input,
        ErrorSeverity::Recoverable,
        2,
        0x27,
        120);

    std::array<ErrorInfo, 4> active{};
    assert(storage.CopyActive(
        active.data(), active.size()) == 1);
    assert(active[0].firstSeenTick == 100);
    assert(active[0].lastSeenTick == 120);
    assert(active[0].occurrences == 2);
    assert(active[0].nativeCode == 2);
    assert(active[0].severity ==
        ErrorSeverity::Recoverable);

    std::array<ErrorInfo, 4> history{};
    assert(storage.CopyHistory(
        history.data(), history.size()) == 1);
    assert(history[0].occurrences == 2);
}

static void TestContextsAreIndependent()
{
    ErrorStorage storage;

    storage.Report(
        ErrorCode::SampleMissing,
        ErrorDomain::Storage,
        ErrorSeverity::Warning,
        0,
        1,
        10);
    storage.Report(
        ErrorCode::SampleMissing,
        ErrorDomain::Storage,
        ErrorSeverity::Warning,
        0,
        2,
        11);

    assert(storage.IsActive(
        ErrorCode::SampleMissing, 1));
    assert(storage.IsActive(
        ErrorCode::SampleMissing, 2));

    storage.Clear(ErrorCode::SampleMissing, 1);
    assert(!storage.IsActive(
        ErrorCode::SampleMissing, 1));
    assert(storage.IsActive(
        ErrorCode::SampleMissing, 2));
}

static void TestFatalAndClearAll()
{
    ErrorStorage storage;

    storage.Report(
        ErrorCode::I2sInitFailed,
        ErrorDomain::I2s,
        ErrorSeverity::Fatal);

    assert(storage.HasFatal());
    storage.ClearAll();
    assert(!storage.HasFatal());
}

static void TestMostSevereAndActiveCount()
{
    ErrorStorage storage;

    storage.Report(
        ErrorCode::SampleMissing,
        ErrorDomain::Storage,
        ErrorSeverity::Warning,
        0,
        1,
        10);
    storage.Report(
        ErrorCode::I2sWriteFailed,
        ErrorDomain::I2s,
        ErrorSeverity::Recoverable,
        -1,
        2,
        20);

    assert(storage.GetActiveCount() == 2);

    ErrorInfo mostSevere{};
    assert(storage.GetMostSevere(mostSevere));
    assert(mostSevere.code ==
        ErrorCode::I2sWriteFailed);

    storage.Clear(ErrorCode::I2sWriteFailed);
    assert(storage.GetActiveCount() == 1);
    assert(storage.GetMostSevere(mostSevere));
    assert(mostSevere.code ==
        ErrorCode::SampleMissing);
}

static void TestSystemStatus()
{
    SystemStatus status;
    assert(status.GetState() ==
        SystemState::Starting);

    status.SetState(SystemState::Degraded);
    assert(status.GetState() ==
        SystemState::Degraded);

    status.SetState(SystemState::Fatal);
    assert(status.GetState() ==
        SystemState::Fatal);
}

static void TestTryReport()
{
    ErrorStorage storage;

    assert(storage.TryReport(
        ErrorCode::DisplayUpdateFailed,
        ErrorDomain::Display,
        ErrorSeverity::Recoverable,
        -2,
        0x3C,
        50));
    assert(storage.IsActive(
        ErrorCode::DisplayUpdateFailed,
        0x3C));
    assert(storage.GetDroppedCount() == 0);
}

static void TestHistoryWrapsInOrder()
{
    ErrorStorage storage;
    constexpr size_t extra = 5;

    for (size_t i = 0;
         i < ErrorStorage::kHistoryCapacity + extra;
         ++i) {
        storage.Report(
            ErrorCode::SampleMissing,
            ErrorDomain::Storage,
            ErrorSeverity::Warning,
            0,
            static_cast<uint32_t>(i),
            static_cast<uint32_t>(i));
    }

    std::array<
        ErrorInfo,
        ErrorStorage::kHistoryCapacity> history{};
    assert(storage.CopyHistory(
        history.data(), history.size()) ==
        history.size());

    for (size_t i = 0; i < history.size(); ++i) {
        assert(history[i].context ==
            static_cast<uint32_t>(i + extra));
    }

    assert(storage.GetDroppedCount() == extra);
}

static void TestConcurrentReports()
{
    ErrorStorage storage;
    constexpr size_t threadCount = 4;
    constexpr size_t reportsPerThread = 1000;
    std::vector<std::thread> threads;

    for (size_t thread = 0;
         thread < threadCount;
         ++thread) {
        threads.emplace_back([&storage, thread]() {
            for (size_t report = 0;
                 report < reportsPerThread;
                 ++report) {
                storage.Report(
                    ErrorCode::CommandQueueFull,
                    ErrorDomain::FreeRtos,
                    ErrorSeverity::Warning,
                    0,
                    static_cast<uint32_t>(thread),
                    static_cast<uint32_t>(report));
            }
        });
    }

    for (std::thread& thread : threads) {
        thread.join();
    }

    std::array<ErrorInfo, threadCount> active{};
    assert(storage.CopyActive(
        active.data(), active.size()) ==
        threadCount);

    uint32_t total = 0;

    for (const ErrorInfo& error : active) {
        total += error.occurrences;
    }

    assert(total ==
        threadCount * reportsPerThread);
    assert(storage.GetDroppedCount() == 0);
}

int main()
{
    TestReportAndClear();
    TestDeduplicationAndSeverity();
    TestContextsAreIndependent();
    TestFatalAndClearAll();
    TestMostSevereAndActiveCount();
    TestSystemStatus();
    TestTryReport();
    TestHistoryWrapsInOrder();
    TestConcurrentReports();
    return 0;
}
