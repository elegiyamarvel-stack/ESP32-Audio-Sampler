#pragma once

#include <atomic>

#include "Sample.hpp"
#include "IAudioOutput.hpp"
#include "WavReader.hpp"

class AudioEngine {
public:
    explicit AudioEngine(IAudioOutput& output);

    bool Play(const Sample& sample);

    void Stop();

private:

    IAudioOutput& output_;

    WavReader wavReader_;

    std::atomic<bool> stopRequested_{false};
};
