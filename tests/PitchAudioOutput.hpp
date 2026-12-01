
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include <soundtouch/SoundTouch.h>

#include "audio/IAudioOutput.hpp"

class PitchAudioOutput : public IAudioOutput {
public:
    explicit PitchAudioOutput(IAudioOutput& output);

    void SetSemitones(int semitones);

    bool Configure(const WavInfo& info) override;
    bool Write(const uint8_t* data, size_t size) override;
    void Stop() override;

private:
    bool Drain();

    IAudioOutput& output_;
    soundtouch::SoundTouch processor_;

    int semitones_ = 0;
    uint16_t channels_ = 0;
    bool configured_ = false;
    bool failed_ = false;

    std::vector<soundtouch::SAMPLETYPE> input_;
    std::vector<soundtouch::SAMPLETYPE> outputBuffer_;
    std::vector<uint8_t> pcmBuffer_;
};
