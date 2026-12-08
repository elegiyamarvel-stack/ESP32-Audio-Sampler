#include <cassert>

#include "diagnostics/HealthPolicy.hpp"

static void TestHealthySnapshot()
{
    const HealthAssessment result =
        HealthPolicy::Evaluate({
            HealthPolicy::kLowHeapBytes + 1,
            HealthPolicy::kLowHeapBytes + 1,
            HealthPolicy::kLowStackBytes
        });

    assert(!result.lowHeap);
    assert(!result.criticalHeap);
    assert(!result.lowStack);
    assert(!result.criticalStack);
}

static void TestHeapFaultInjection()
{
    HealthAssessment result =
        HealthPolicy::Evaluate({
            HealthPolicy::kLowHeapBytes - 1,
            HealthPolicy::kLowHeapBytes - 1,
            HealthPolicy::kLowStackBytes
        });
    assert(result.lowHeap);
    assert(!result.criticalHeap);

    result = HealthPolicy::Evaluate({
        HealthPolicy::kCriticalHeapBytes - 1,
        HealthPolicy::kCriticalHeapBytes - 1,
        HealthPolicy::kLowStackBytes
    });
    assert(result.lowHeap);
    assert(result.criticalHeap);
}

static void TestHistoricalHeapFloor()
{
    const HealthAssessment result =
        HealthPolicy::Evaluate({
            HealthPolicy::kLowHeapBytes + 4096,
            HealthPolicy::kLowHeapBytes - 1,
            HealthPolicy::kLowStackBytes
        });
    assert(result.lowHeap);
}

static void TestStackFaultInjection()
{
    HealthAssessment result =
        HealthPolicy::Evaluate({
            HealthPolicy::kLowHeapBytes,
            HealthPolicy::kLowHeapBytes,
            HealthPolicy::kLowStackBytes - 1
        });
    assert(result.lowStack);
    assert(!result.criticalStack);

    result = HealthPolicy::Evaluate({
        HealthPolicy::kLowHeapBytes,
        HealthPolicy::kLowHeapBytes,
        HealthPolicy::kCriticalStackBytes - 1
    });
    assert(result.lowStack);
    assert(result.criticalStack);
}

int main()
{
    TestHealthySnapshot();
    TestHeapFaultInjection();
    TestHistoricalHeapFloor();
    TestStackFaultInjection();
    return 0;
}
