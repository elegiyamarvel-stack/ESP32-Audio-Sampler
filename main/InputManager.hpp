
#pragma once

#include <cstdint>

#include "SampleManager.hpp"

class InputManager {
public:
    using PadCallback = void (*)(
        uint8_t pad,
        void* context
    );

    InputManager(
        SampleManager& samples,
        PadCallback callback,
        void* context
    );

    void HandlePadPress(uint8_t pad);

private:

    SampleManager& samples_;
    
    PadCallback callback_;
    
    void* context_;
};
