#include "audio/PitchControl.hpp"

bool PitchControl::Increase()
{
    if (semitones_ >= kMaximum) {
        return false;
    }

    ++semitones_;
    return true;
}

bool PitchControl::Decrease()
{
    if (semitones_ <= kMinimum) {
        return false;
    }

    --semitones_;
    return true;
}

bool PitchControl::Reset()
{
    if (semitones_ == 0) {
        return false;
    }

    semitones_ = 0;
    return true;
}

int8_t PitchControl::GetSemitones() const
{
    return semitones_;
}
