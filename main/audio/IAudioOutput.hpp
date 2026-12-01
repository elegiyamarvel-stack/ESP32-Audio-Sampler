
#pragma once

#include <cstddef>
#include <cstdint>

#include "audio/WavReader.hpp"

class IAudioOutput {
public:
    virtual ~IAudioOutput() = default;

    virtual bool Configure(const WavInfo& info) = 0;

    virtual bool Write(
        const uint8_t* data,
        size_t size
    ) = 0;

    // Complete queued playback before stopping. Outputs
    // without asynchronous buffering can use Stop directly.
    virtual void Finish() {
        Stop();
    }

    virtual void Stop() = 0;
};
