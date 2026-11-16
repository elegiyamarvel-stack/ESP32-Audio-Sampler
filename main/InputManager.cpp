#include "InputManager.hpp"

InputManager::InputManager(
    SampleManager& samples,
    PadCallback callback,
    void* context
)
    : samples_(samples),
      callback_(callback),
      context_(context)
{
}

void InputManager::HandlePadPress(uint8_t pad)
{

    if (pad < 1 || pad > 16) {
        return;
    }

    const Sample* sample = samples_.GetSample(pad);

    if (sample == nullptr) {
        return;
    }

    if (callback_ != nullptr) {
        callback_(pad, context_);
    }
}
