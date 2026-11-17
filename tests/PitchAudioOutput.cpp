
#include "PitchAudioOutput.hpp"

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <cstdint>

namespace {

constexpr unsigned kOutputFrames = 2048;

int16_t Decode16(const uint8_t* p)
{
    const uint16_t raw =
        static_cast<uint16_t>(p[0]) |
        (static_cast<uint16_t>(p[1]) << 8);

    const int32_t signedValue =
        raw >= 32768 ? static_cast<int32_t>(raw) - 65536
                     : static_cast<int32_t>(raw);

    return static_cast<int16_t>(signedValue);
}

void Encode16(uint8_t* p, int16_t value)
{
    const auto raw = static_cast<uint16_t>(value);

    p[0] = static_cast<uint8_t>(raw & 0xFF);
    p[1] = static_cast<uint8_t>((raw >> 8) & 0xFF);
}

}

PitchAudioOutput::PitchAudioOutput(IAudioOutput& output)
    : output_(output)
{
}

void PitchAudioOutput::SetSemitones(int semitones)
{
    semitones_ = std::clamp(semitones, -12, 12);
}

bool PitchAudioOutput::Configure(const WavInfo& info)
{
    configured_ = false;
    failed_ = false;

    if (info.bitsPerSample != 16 ||
        (info.channels != 1 && info.channels != 2) ||
        (info.sampleRate != 44100 &&
         info.sampleRate != 48000)) {
        return false;
    }

    channels_ = info.channels;

    processor_.clear();
    processor_.setSampleRate(info.sampleRate);
    processor_.setChannels(channels_);
    processor_.setTempo(1.0f);
    processor_.setRate(1.0f);
    processor_.setPitchSemiTones(
        static_cast<float>(semitones_));

    outputBuffer_.resize(
        kOutputFrames * channels_);

    configured_ = output_.Configure(info);
    return configured_;
}

bool PitchAudioOutput::Write(
    const uint8_t* data, size_t size)
{
    if (!configured_ || failed_ || !data ||
        size == 0 || size % (channels_ * 2) != 0) {
        return false;
    }

    // Zero semitones: bypass SoundTouch.
    if (semitones_ == 0) {
        failed_ = !output_.Write(data, size);
        return !failed_;
    }

    const size_t count = size / 2;

    input_.resize(count);

    for (size_t i = 0; i < count; ++i) {
        const float normalized =
            static_cast<float>(Decode16(data + 2 * i))
            / 32768.0f;

        if constexpr (
            std::is_floating_point_v<
                soundtouch::SAMPLETYPE>) {
            input_[i] = normalized;
        } else {
            input_[i] = static_cast<
                soundtouch::SAMPLETYPE>(
                    Decode16(data + 2 * i));
        }
    }

    const unsigned frames =
        static_cast<unsigned>(count / channels_);

    processor_.putSamples(input_.data(), frames);

    failed_ = !Drain();
    return !failed_;
}

bool PitchAudioOutput::Drain()
{
    while (true) {
        const unsigned frames =
            processor_.receiveSamples(
                outputBuffer_.data(),
                kOutputFrames);

        if (frames == 0) {
            return true;
        }

        const size_t count =
            static_cast<size_t>(frames) * channels_;

        pcmBuffer_.resize(count * 2);

        for (size_t i = 0; i < count; ++i) {
            float value =
                static_cast<float>(outputBuffer_[i]);

            if constexpr (
                std::is_floating_point_v<
                    soundtouch::SAMPLETYPE>) {
                value *= 32768.0f;
            }

            value = std::clamp(
                value, -32768.0f, 32767.0f);

            const int16_t pcm =
                static_cast<int16_t>(std::lround(value));

            Encode16(pcmBuffer_.data() + i * 2, pcm);
        }

        if (!output_.Write(
                pcmBuffer_.data(),
                pcmBuffer_.size())) {
            return false;
        }
    }
}

void PitchAudioOutput::Stop()
{
    if (!configured_) {
        return;
    }

    if (semitones_ != 0 && !failed_) {
        processor_.flush();
        Drain();
    }

    output_.Stop();
    processor_.clear();

    configured_ = false;
}
