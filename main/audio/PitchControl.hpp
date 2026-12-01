#pragma once

#include <cstdint>

class PitchControl {
public:
    bool Increase();
    bool Decrease();
    bool Reset();

    int8_t GetSemitones() const;

private:
    static constexpr int8_t kMinimum = -12;
    static constexpr int8_t kMaximum = 12;

    int8_t semitones_ = 0;
};
