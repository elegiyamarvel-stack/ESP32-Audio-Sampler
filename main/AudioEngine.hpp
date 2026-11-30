#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "Sample.hpp"
#include "IAudioOutput.hpp"
#include "WavReader.hpp"

enum class PlaybackState {
    Stopped,
    Playing,
    Paused
};

enum class PlaybackStepResult {
    Idle,
    Playing,
    Finished,
    Stopped,
    Error
};

class AudioEngine {
public:
    explicit AudioEngine(IAudioOutput& output);
    ~AudioEngine();

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    bool Play(const Sample& sample);

    bool Start(const Sample& sample);
    PlaybackStepResult ProcessBlock();

    bool Pause();
    bool Resume();
    void Stop();
    void RequestStop();
    bool Restart();

    PlaybackState GetState() const;
    bool HasSelectedSample() const;

    uint32_t GetPositionBytes() const;
    uint32_t GetDurationBytes() const;
    uint32_t GetPositionMs() const;
    uint32_t GetDurationMs() const;

private:
    static constexpr size_t kBufferSize = 2048;

    void CloseFile();
    void StopInternal(bool resetPosition);
    PlaybackStepResult FailPlayback();
    uint32_t BytesToMs(uint32_t bytes) const;

    IAudioOutput& output_;
    WavReader wavReader_;

    FILE* file_ = nullptr;
    WavInfo info_{};
    Sample selectedSample_{};
    std::array<uint8_t, kBufferSize> buffer_{};

    uint32_t positionBytes_ = 0;
    PlaybackState state_ = PlaybackState::Stopped;
    bool hasSelectedSample_ = false;

    std::atomic<bool> stopRequested_{false};
};
