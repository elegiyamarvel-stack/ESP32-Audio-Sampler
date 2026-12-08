#pragma once

#include <cstddef>
#include <cstdint>

struct HealthSnapshot {
    size_t freeHeapBytes = 0;
    size_t minimumFreeHeapBytes = 0;
    uint32_t stackFreeBytes = 0;
};

struct HealthAssessment {
    bool lowHeap = false;
    bool criticalHeap = false;
    bool lowStack = false;
    bool criticalStack = false;
};

class HealthPolicy {
public:
    static constexpr size_t kLowHeapBytes = 32U * 1024U;
    static constexpr size_t kCriticalHeapBytes = 16U * 1024U;
    static constexpr uint32_t kLowStackBytes = 768;
    static constexpr uint32_t kCriticalStackBytes = 384;

    static HealthAssessment Evaluate(
        const HealthSnapshot& snapshot)
    {
        const size_t heapFloor =
            snapshot.minimumFreeHeapBytes <
                    snapshot.freeHeapBytes
                ? snapshot.minimumFreeHeapBytes
                : snapshot.freeHeapBytes;

        return {
            heapFloor < kLowHeapBytes,
            heapFloor < kCriticalHeapBytes,
            snapshot.stackFreeBytes < kLowStackBytes,
            snapshot.stackFreeBytes <
                kCriticalStackBytes
        };
    }
};
