#include "audio/PlaybackRateAudioOutput.hpp"

#include <algorithm>
#include <cmath>

PlaybackRateAudioOutput::PlaybackRateAudioOutput(
    IAudioOutput& output)
    : output_(output)
{
}

void PlaybackRateAudioOutput::SetSemitones(int semitones)
{
    semitones_ = std::clamp(semitones, -12, 12);
    targetRate_ = std::pow(
        2.0f,
        static_cast<float>(semitones_) / 12.0f);

    if (!configured_) {
        currentRate_ = targetRate_;
    }
}

int PlaybackRateAudioOutput::GetSemitones() const
{
    return semitones_;
}

float PlaybackRateAudioOutput::GetRate() const
{
    return targetRate_;
}

uint32_t PlaybackRateAudioOutput::GetOutputPositionMs() const
{
    if (sampleRate_ == 0) {
        return 0;
    }

    return static_cast<uint32_t>(
        outputFrames_ * 1000ULL / sampleRate_);
}

void PlaybackRateAudioOutput::
    PreservePositionOnNextConfigure()
{
    preservePositionOnConfigure_ = true;
}

bool PlaybackRateAudioOutput::Configure(
    const WavInfo& info)
{
    ResetStream();

    if (info.bitsPerSample != 16 ||
        (info.channels != 1 && info.channels != 2) ||
        info.sampleRate == 0) {
        return false;
    }

    channels_ = info.channels;
    sampleRate_ = info.sampleRate;

    if (!preservePositionOnConfigure_) {
        outputFrames_ = 0;
    }

    preservePositionOnConfigure_ = false;
    currentRate_ = targetRate_;
    configured_ = output_.Configure(info);
    return configured_;
}

int16_t PlaybackRateAudioOutput::Decode16(
    const uint8_t* data)
{
    const uint16_t raw =
        static_cast<uint16_t>(data[0]) |
        (static_cast<uint16_t>(data[1]) << 8U);

    const int32_t value =
        raw >= 0x8000U
            ? static_cast<int32_t>(raw) - 65536
            : static_cast<int32_t>(raw);

    return static_cast<int16_t>(value);
}

void PlaybackRateAudioOutput::Encode16(
    uint8_t* data,
    int16_t value)
{
    const uint16_t raw = static_cast<uint16_t>(value);
    data[0] = static_cast<uint8_t>(raw & 0xFFU);
    data[1] = static_cast<uint8_t>(raw >> 8U);
}

bool PlaybackRateAudioOutput::Write(
    const uint8_t* data,
    size_t size)
{
    const size_t frameBytes =
        static_cast<size_t>(channels_) * 2U;

    if (!configured_ || failed_ || !data ||
        size == 0 || frameBytes == 0 ||
        size % frameBytes != 0) {
        return false;
    }

    const size_t frameCount = size / frameBytes;
    size_t firstNewFrame = 0;

    if (!havePreviousFrame_) {
        for (uint16_t channel = 0;
             channel < channels_;
             ++channel) {
            previousFrame_[channel] =
                static_cast<float>(Decode16(
                    data + channel * 2U));
        }

        havePreviousFrame_ = true;
        firstNewFrame = 1;
    }

    const size_t newFrameCount =
        frameCount - firstNewFrame;

    while (phase_ <
           static_cast<double>(newFrameCount)) {
        const size_t interval =
            static_cast<size_t>(phase_);
        const float fraction = static_cast<float>(
            phase_ - static_cast<double>(interval));
        std::array<float, 2> frame{};

        for (uint16_t channel = 0;
             channel < channels_;
             ++channel) {
            const float left =
                interval == 0
                    ? previousFrame_[channel]
                    : static_cast<float>(Decode16(
                        data +
                        (firstNewFrame + interval - 1U) *
                            frameBytes +
                        channel * 2U));

            const float right =
                static_cast<float>(Decode16(
                    data +
                    (firstNewFrame + interval) *
                        frameBytes +
                    channel * 2U));

            frame[channel] =
                left + (right - left) * fraction;
        }

        if (!EmitFrame(frame)) {
            failed_ = true;
            return false;
        }

        phase_ += currentRate_;
        MoveRateTowardTarget();
    }

    if (newFrameCount != 0) {
        const uint8_t* last =
            data + (frameCount - 1U) * frameBytes;

        for (uint16_t channel = 0;
             channel < channels_;
             ++channel) {
            previousFrame_[channel] =
                static_cast<float>(Decode16(
                    last + channel * 2U));
        }

        phase_ -= static_cast<double>(newFrameCount);
    }

    // Do not retain audible PCM between AudioEngine blocks.
    // This keeps Pause/Stop responsive and avoids losing a
    // buffered fragment when playback is paused.
    if (!FlushOutput()) {
        failed_ = true;
        return false;
    }

    return true;
}

bool PlaybackRateAudioOutput::EmitFrame(
    const std::array<float, 2>& frame)
{
    const size_t frameBytes =
        static_cast<size_t>(channels_) * 2U;

    if (outputBytes_ + frameBytes >
        outputBuffer_.size()) {
        if (!FlushOutput()) {
            return false;
        }
    }

    for (uint16_t channel = 0;
         channel < channels_;
         ++channel) {
        const float limited = std::clamp(
            frame[channel], -32768.0f, 32767.0f);
        const int16_t sample =
            static_cast<int16_t>(std::lround(limited));

        Encode16(
            outputBuffer_.data() +
                outputBytes_ + channel * 2U,
            sample);
    }

    outputBytes_ += frameBytes;
    ++outputFrames_;
    return true;
}

bool PlaybackRateAudioOutput::FlushOutput()
{
    if (outputBytes_ == 0) {
        return true;
    }

    if (!output_.Write(
            outputBuffer_.data(), outputBytes_)) {
        return false;
    }

    outputBytes_ = 0;
    return true;
}

void PlaybackRateAudioOutput::MoveRateTowardTarget()
{
    const float difference =
        targetRate_ - currentRate_;

    if (std::fabs(difference) <=
        kRateSlewPerFrame) {
        currentRate_ = targetRate_;
    } else {
        currentRate_ +=
            difference > 0.0f
                ? kRateSlewPerFrame
                : -kRateSlewPerFrame;
    }
}

void PlaybackRateAudioOutput::Finish()
{
    if (!configured_) {
        return;
    }

    // Hold the final source frame for the remaining fractional
    // interval so slow rates do not truncate the WAV tail.
    while (havePreviousFrame_ && phase_ < 1.0) {
        if (!EmitFrame(previousFrame_)) {
            failed_ = true;
            break;
        }

        phase_ += currentRate_;
        MoveRateTowardTarget();
    }

    if (!failed_) {
        failed_ = !FlushOutput();
    }

    if (failed_) {
        output_.Stop();
    } else {
        output_.Finish();
    }

    configured_ = false;
    ResetStream();
}

void PlaybackRateAudioOutput::Stop()
{
    if (configured_) {
        output_.Stop();
    }

    configured_ = false;
    ResetStream();
}

void PlaybackRateAudioOutput::ResetStream()
{
    outputBytes_ = 0;
    phase_ = 0.0;
    havePreviousFrame_ = false;
    failed_ = false;
    previousFrame_.fill(0.0f);
}
