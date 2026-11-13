
#pragma once

#include <cstdint>

#include "SampleManager.hpp"
#include "AudioEngine.hpp"

class InputManager {
public:
    InputManager(const SampleManager& samples,
                 AudioEngine& audio);

    bool HandlePadPress(uint8_t padId);

private:
    const SampleManager& samples_;
    AudioEngine& audio_;
};
