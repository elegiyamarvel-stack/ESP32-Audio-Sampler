#include "model/SampleManager.hpp"

bool SampleManager::AssignSample(const Sample& sample)
{
    if (sample.padId < 1 || sample.padId > kPadCount) {
        return false;
    }

    samples_[sample.padId - 1] = sample;
    return true;
}

const Sample* SampleManager::GetSample(uint8_t padId) const
{
    if (padId < 1 || padId > kPadCount) {
        return nullptr;
    }

    const auto& item = samples_[padId - 1];

    if (!item.has_value()) {
        return nullptr;
    }

    return &item.value();
}

void SampleManager::ClearAll()
{
    for (auto& sample : samples_) {
        sample.reset();
    }
}
