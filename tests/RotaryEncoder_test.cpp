#include <cassert>
#include <cstdint>
#include <iostream>

#include "input/RotaryEncoder.hpp"
#include "audio/VolumeControl.hpp"

static RotaryEncoderUpdate Update(
    RotaryEncoder& encoder,
    uint8_t state,
    uint32_t timeMs,
    bool buttonDown = false)
{
    return encoder.Update(
        (state & 0x02U) != 0,
        (state & 0x01U) != 0,
        buttonDown,
        timeMs);
}

static void TestClockwise()
{
    RotaryEncoder encoder;
    Update(encoder, 3, 0);

    assert(Update(encoder, 1, 1).steps == 0);
    assert(Update(encoder, 0, 2).steps == 1);
}

static void TestCounterclockwise()
{
    RotaryEncoder encoder;
    Update(encoder, 3, 0);

    assert(Update(encoder, 2, 1).steps == 0);
    assert(Update(encoder, 0, 2).steps == -1);
}

static void TestFastRotation()
{
    RotaryEncoder encoder;
    Update(encoder, 3, 0);

    int steps = 0;
    const uint8_t states[] = {
        1, 0,
        2, 3,
        1, 0
    };

    for (uint32_t i = 0; i < sizeof(states); ++i) {
        steps += Update(
            encoder, states[i], i + 1).steps;
    }

    assert(steps == 3);
}

static void TestContactBounce()
{
    RotaryEncoder encoder;
    Update(encoder, 3, 0);

    int steps = 0;
    const uint8_t states[] = {
        1, 3, 1, 3, // Bounce around the first edge.
        1, 0        // One complete clockwise detent.
    };

    for (uint32_t i = 0; i < sizeof(states); ++i) {
        steps += Update(
            encoder, states[i], i + 1).steps;
    }

    assert(steps == 1);
}

static void TestInvalidAndStationaryInput()
{
    RotaryEncoder encoder;
    Update(encoder, 3, 0);

    for (uint32_t time = 1; time < 20; ++time) {
        assert(Update(
            encoder, 3, time).steps == 0);
    }

    // Both bits changing together is not valid quadrature.
    assert(Update(encoder, 0, 20).steps == 0);
    assert(Update(encoder, 3, 21).steps == 0);
}

static void TestButtonDebounce()
{
    RotaryEncoder encoder;
    Update(encoder, 3, 0, false);

    assert(!Update(
        encoder, 3, 1, true).buttonPressed);
    assert(!Update(
        encoder, 3, 8, false).buttonPressed);
    assert(!Update(
        encoder, 3, 10, true).buttonPressed);
    assert(!Update(
        encoder, 3, 29, true).buttonPressed);
    assert(Update(
        encoder, 3, 30, true).buttonPressed);
    assert(!Update(
        encoder, 3, 50, true).buttonPressed);

    // Debounce release, then recognize the next press.
    Update(encoder, 3, 51, false);
    Update(encoder, 3, 71, false);
    Update(encoder, 3, 72, true);
    assert(Update(
        encoder, 3, 92, true).buttonPressed);
}

static void TestVolumeLimitsAndMute()
{
    VolumeControl volume(80);

    for (int i = 0; i < 10; ++i) {
        volume.Increase();
    }
    assert(volume.GetPercent() == 100);
    assert(!volume.Increase());

    for (int i = 0; i < 25; ++i) {
        volume.Decrease();
    }
    assert(volume.GetPercent() == 0);
    assert(!volume.Decrease());

    volume.Increase();
    assert(volume.GetPercent() == 5);

    volume.ToggleMute();
    assert(volume.IsMuted());
    assert(volume.GetPercent() == 5);

    volume.Increase();
    assert(volume.IsMuted());
    assert(volume.GetPercent() == 10);

    volume.ToggleMute();
    assert(!volume.IsMuted());
    assert(volume.GetPercent() == 10);
}

static void TestSafeDefaultVolume()
{
    VolumeControl volume;
    assert(volume.GetPercent() == 50);
}

int main()
{
    TestClockwise();
    TestCounterclockwise();
    TestFastRotation();
    TestContactBounce();
    TestInvalidAndStationaryInput();
    TestButtonDebounce();
    TestVolumeLimitsAndMute();
    TestSafeDefaultVolume();

    std::cout
        << "All rotary encoder tests passed!\n";
    return 0;
}
