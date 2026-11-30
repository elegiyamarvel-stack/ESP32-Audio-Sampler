
#include "DspAudioOutput.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr float kCutoffHz = 1500.0f;
}

DspAudioOutput::DspAudioOutput(IAudioOutput& output)
    : output_(output)
{
}

void DspAudioOutput::SetGain(float gain)
{
    if (std::isfinite(gain)) {
        gain_ = std::clamp(gain, 0.0f, 2.0f);
    }
}

void DspAudioOutput::SetFilterEnabled(bool enabled)
{
    filterEnabled_ = enabled;
}

void DspAudioOutput::SetSilenced(bool silenced)
{
    silenced_ = silenced;
}

bool DspAudioOutput::Configure(const WavInfo& info)
{
    configured_ = false;

    if (info.bitsPerSample != 16 ||
        (info.channels != 1 && info.channels != 2) ||
        info.sampleRate == 0) {
        return false;
    }

    channels_ = info.channels;
    previous_.fill(0.0f);

    alpha_ = 1.0f - std::exp(
        -2.0f * kPi * kCutoffHz /
        static_cast<float>(info.sampleRate)
    );

    configured_ = output_.Configure(info);
    return configured_;
}

bool DspAudioOutput::Write(
    const uint8_t* data, size_t size)
{
    if (!configured_ || !data || size == 0 ||
        size % (channels_ * 2) != 0) {
        return false;
    }

    const size_t frameBytes =
        static_cast<size_t>(channels_) * 2U;
    size_t inputOffset = 0;

    while (inputOffset < size) {
        size_t chunk = std::min(
            buffer_.size(), size - inputOffset);
        chunk -= chunk % frameBytes;

        if (chunk == 0) {
            return false;
        }

        std::memcpy(
            buffer_.data(), data + inputOffset, chunk);

        const size_t count = chunk / 2U;

        for (size_t i = 0; i < count; ++i) {
            const size_t offset = i * 2U;
            const size_t channel = i % channels_;

            const uint16_t raw =
                static_cast<uint16_t>(buffer_[offset]) |
                (static_cast<uint16_t>(
                    buffer_[offset + 1]) << 8U);

            const int32_t signedSample =
                raw >= 0x8000
                    ? static_cast<int32_t>(raw) - 65536
                    : static_cast<int32_t>(raw);

            float value = silenced_
                ? 0.0f
                : static_cast<float>(signedSample) * gain_;

            if (filterEnabled_) {
                previous_[channel] +=
                    alpha_ * (value - previous_[channel]);

                value = previous_[channel];
            }

            value = std::clamp(
                value, -32768.0f, 32767.0f);

            const int32_t result =
                static_cast<int32_t>(std::lround(value));
            const uint16_t encoded =
                static_cast<uint16_t>(result);

            buffer_[offset] =
                static_cast<uint8_t>(encoded & 0xFFU);
            buffer_[offset + 1U] =
                static_cast<uint8_t>(encoded >> 8U);
        }

        if (!output_.Write(buffer_.data(), chunk)) {
            return false;
        }

        inputOffset += chunk;
    }

    return true;
}

void DspAudioOutput::Finish()
{
    output_.Finish();
    configured_ = false;
}

void DspAudioOutput::Stop()
{
    output_.Stop();
    configured_ = false;
}
