
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "model/Sample.hpp"

class SampleManager {
public:
    static constexpr size_t kPadCount = 16;

    bool AssignSample(const Sample& sample);
    const Sample* GetSample(uint8_t padId) const;
    void ClearAll();

private:
    std::array<std::optional<Sample>, kPadCount> samples_{};
};
