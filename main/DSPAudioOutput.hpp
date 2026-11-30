
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "IAudioOutput.hpp"

class DspAudioOutput : public IAudioOutput {
public:
    explicit DspAudioOutput(IAudioOutput& output);

    void SetGain(float gain);
    void SetFilterEnabled(bool enabled);
    void SetSilenced(bool silenced);

    bool Configure(const WavInfo& info) override;
    bool Write(const uint8_t* data, size_t size) override;
    void Finish() override;
    void Stop() override;

private:
    IAudioOutput& output_;

    float gain_ = 1.0f;
    bool filterEnabled_ = false;
    bool silenced_ = false;

    float alpha_ = 0.0f;
    std::array<float, 2> previous_{};

    uint16_t channels_ = 0;
    bool configured_ = false;

    std::vector<uint8_t> buffer_;
};
