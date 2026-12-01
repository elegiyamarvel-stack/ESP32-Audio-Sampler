#include "audio/VolumeControl.hpp"

#include <algorithm>

VolumeControl::VolumeControl(uint8_t initialPercent)
    : percent_(std::min<uint8_t>(initialPercent, 100))
{
}

bool VolumeControl::Increase(uint8_t step)
{
    const uint8_t next = static_cast<uint8_t>(
        std::min<unsigned>(
            100U,
            static_cast<unsigned>(percent_) + step));

    if (next == percent_) {
        return false;
    }

    percent_ = next;
    return true;
}

bool VolumeControl::Decrease(uint8_t step)
{
    const uint8_t next =
        step >= percent_
            ? 0
            : static_cast<uint8_t>(percent_ - step);

    if (next == percent_) {
        return false;
    }

    percent_ = next;
    return true;
}

void VolumeControl::ToggleMute()
{
    muted_ = !muted_;
}

uint8_t VolumeControl::GetPercent() const
{
    return percent_;
}

bool VolumeControl::IsMuted() const
{
    return muted_;
}
