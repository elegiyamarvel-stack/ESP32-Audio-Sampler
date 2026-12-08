#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "audio/IAudioOutput.hpp"

// Streaming linear resampler. Changing the rate changes pitch and
// duration together; it does not preserve tempo.
class PlaybackRateAudioOutput : public IAudioOutput {
public:
    explicit PlaybackRateAudioOutput(IAudioOutput& output);

    void SetSemitones(int semitones);
    int GetSemitones() const;
    float GetRate() const;
    uint32_t GetOutputPositionMs() const;
    void PreservePositionOnNextConfigure();

    bool Configure(const WavInfo& info) override;
    bool Write(const uint8_t* data, size_t size) override;
    void Finish() override;
    void Stop() override;

private:
    static constexpr size_t kOutputBufferBytes = 2048;
    static constexpr float kRateSlewPerFrame = 0.002f;

    static int16_t Decode16(const uint8_t* data);
    static void Encode16(uint8_t* data, int16_t value);

    bool EmitFrame(const std::array<float, 2>& frame);
    bool FlushOutput();
    void MoveRateTowardTarget();
    void ResetStream();

    IAudioOutput& output_;

    std::array<uint8_t, kOutputBufferBytes> outputBuffer_{};
    std::array<float, 2> previousFrame_{};

    size_t outputBytes_ = 0;
    uint16_t channels_ = 0;
    int semitones_ = 0;

    double phase_ = 0.0;
    float currentRate_ = 1.0f;
    float targetRate_ = 1.0f;
    uint32_t sampleRate_ = 0;
    uint64_t outputFrames_ = 0;
    bool preservePositionOnConfigure_ = false;

    bool havePreviousFrame_ = false;
    bool configured_ = false;
    bool failed_ = false;
};
