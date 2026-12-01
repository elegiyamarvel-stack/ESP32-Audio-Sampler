#include "input/RotaryEncoder.hpp"

namespace {

// Index: previous AB in bits 3:2, current AB in bits 1:0.
// CLK is A (bit 1), DT is B (bit 0). Invalid two-bit jumps
// produce zero and reset the partial movement.
// Signs match the observed physical GPA5=CLK, GPA6=DT
// connection: positive is clockwise and negative is
// counterclockwise.
constexpr int8_t kTransitionTable[16] = {
     0, -1,  1,  0,
     1,  0,  0, -1,
    -1,  0,  0,  1,
     0,  1, -1,  0
};

}

RotaryEncoderUpdate RotaryEncoder::Update(
    bool clkHigh,
    bool dtHigh,
    bool buttonDown,
    uint32_t nowMs)
{
    RotaryEncoderUpdate result{};

    const uint8_t currentState =
        static_cast<uint8_t>(
            (clkHigh ? 0x02U : 0x00U) |
            (dtHigh ? 0x01U : 0x00U));

    if (!initialized_) {
        previousState_ = currentState;
        buttonCandidate_ = buttonDown;
        buttonStable_ = buttonDown;
        buttonChangedAtMs_ = nowMs;
        initialized_ = true;
        return result;
    }

    if (currentState != previousState_) {
        const uint8_t index = static_cast<uint8_t>(
            (previousState_ << 2U) | currentState);
        const int8_t movement = kTransitionTable[index];

        if (movement == 0) {
            transitionAccumulator_ = 0;
        } else {
            transitionAccumulator_ = static_cast<int8_t>(
                transitionAccumulator_ + movement);

            if (transitionAccumulator_ >=
                kTransitionsPerStep) {
                result.steps = 1;
                transitionAccumulator_ = 0;
            } else if (transitionAccumulator_ <=
                       -kTransitionsPerStep) {
                result.steps = -1;
                transitionAccumulator_ = 0;
            }
        }

        previousState_ = currentState;
    }

    if (buttonDown != buttonCandidate_) {
        buttonCandidate_ = buttonDown;
        buttonChangedAtMs_ = nowMs;
    } else if (
        buttonStable_ != buttonCandidate_ &&
        nowMs - buttonChangedAtMs_ >= kButtonDebounceMs) {
        buttonStable_ = buttonCandidate_;

        if (buttonStable_) {
            result.buttonPressed = true;
        }
    }

    return result;
}
