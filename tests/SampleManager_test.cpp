
#include <cassert>
#include <iostream>
#include <string>

#include "model/SampleManager.hpp"

void TestAssignSample()
{
    SampleManager manager;

    Sample sample{1, "Kick", "/sdcard/pad1.wav"};

    assert(manager.AssignSample(sample));

    const Sample* result = manager.GetSample(1);

    assert(result != nullptr);
    assert(result->padId == 1);
    assert(result->name == "Kick");
    assert(result->path == "/sdcard/pad1.wav");
}

void TestAllPads()
{
    SampleManager manager;

    for (uint8_t pad = 1; pad <= 16; ++pad) {
        Sample sample{
            pad,
            "Pad" + std::to_string(pad),
            "/sdcard/test.wav"
        };

        assert(manager.AssignSample(sample));
    }

    for (uint8_t pad = 1; pad <= 16; ++pad) {
        const Sample* result = manager.GetSample(pad);

        assert(result != nullptr);
        assert(result->padId == pad);
    }
}

void TestInvalidPad()
{
    SampleManager manager;

    assert(!manager.AssignSample(
        {0, "Invalid", "/sdcard/test.wav"}
    ));

    assert(!manager.AssignSample(
        {17, "Invalid", "/sdcard/test.wav"}
    ));

    assert(manager.GetSample(0) == nullptr);
    assert(manager.GetSample(17) == nullptr);
}

void TestEmptyPad()
{
    SampleManager manager;

    assert(manager.GetSample(5) == nullptr);
}

void TestReassignSample()
{
    SampleManager manager;

    assert(manager.AssignSample(
        {1, "Kick", "/sdcard/kick.wav"}
    ));

    assert(manager.AssignSample(
        {1, "Snare", "/sdcard/snare.wav"}
    ));

    const Sample* result = manager.GetSample(1);

    assert(result != nullptr);
    assert(result->name == "Snare");
    assert(result->path == "/sdcard/snare.wav");
}

void TestClearAll()
{
    SampleManager manager;
    assert(manager.AssignSample(
        Sample{1, "Kick", "kick.wav"}));
    assert(manager.AssignSample(
        Sample{16, "Loop", "loop.wav"}));

    manager.ClearAll();

    assert(manager.GetSample(1) == nullptr);
    assert(manager.GetSample(16) == nullptr);
}

int main()
{
    TestAssignSample();
    TestAllPads();
    TestInvalidPad();
    TestEmptyPad();
    TestReassignSample();
    TestClearAll();

    std::cout << "SampleManager: all tests passed!\n";
    return 0;
}
