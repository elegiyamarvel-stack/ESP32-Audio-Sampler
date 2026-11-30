#pragma once

#include <cstdint>

class VolumeControl {
public:
    explicit VolumeControl(uint8_t initialPercent = 95);

    bool Increase(uint8_t step = 5);
    bool Decrease(uint8_t step = 5);
    void ToggleMute();

    uint8_t GetPercent() const;
    bool IsMuted() const;

private:
    uint8_t percent_ = 95;
    bool muted_ = false;
};
