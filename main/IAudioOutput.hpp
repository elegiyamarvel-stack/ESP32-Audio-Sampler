
#pragma once

#include <cstddef>
#include <cstdint>

#include "WavReader.hpp"

class IAudioOutput {
public:
    virtual ~IAudioOutput() = default;

    virtual bool Configure(const WavInfo& info) = 0;

    virtual bool Write(
        const uint8_t* data,
        size_t size
    ) = 0;

    virtual void Stop() = 0;
};
