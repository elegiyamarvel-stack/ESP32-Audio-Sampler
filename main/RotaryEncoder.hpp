#pragma once

#include <cstdint>

struct RotaryEncoderUpdate {
    int8_t steps = 0;
    bool buttonPressed = false;
};

class RotaryEncoder {
public:
    RotaryEncoderUpdate Update(
        bool clkHigh,
        bool dtHigh,
        bool buttonDown,
        uint32_t nowMs);

private:
    // This KY-040/EC11 has a detent after every two valid
    // quadrature transitions (half-step encoder).
    static constexpr int8_t kTransitionsPerStep = 2;
    static constexpr uint32_t kButtonDebounceMs = 20;

    uint8_t previousState_ = 0;
    int8_t transitionAccumulator_ = 0;
    bool initialized_ = false;

    bool buttonCandidate_ = false;
    bool buttonStable_ = false;
    uint32_t buttonChangedAtMs_ = 0;
};
