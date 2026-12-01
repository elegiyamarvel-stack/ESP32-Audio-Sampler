
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "audio/IAudioOutput.hpp"

class PcmGainAudioOutput : public IAudioOutput {
public:
    explicit PcmGainAudioOutput(IAudioOutput& output);

    void SetGain(float gain);
    void SetSilenced(bool silenced);

    bool Configure(const WavInfo& info) override;
    bool Write(const uint8_t* data, size_t size) override;
    void Finish() override;
    void Stop() override;

private:
    IAudioOutput& output_;

    float gain_ = 1.0f;
    bool silenced_ = false;

    uint16_t channels_ = 0;
    bool configured_ = false;

    std::array<uint8_t, 2048> buffer_{};
};
