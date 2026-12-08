#include "audio/AudioEngine.hpp"

#include <algorithm>
#include <cerrno>
#include <climits>

AudioEngine::AudioEngine(IAudioOutput& output)
    : output_(output)
{
}

AudioEngine::~AudioEngine()
{
    StopInternal(true);
}

void AudioEngine::CloseFile()
{
    if (file_ != nullptr) {
        fclose(file_);
        file_ = nullptr;
    }
}

void AudioEngine::StopInternal(bool resetPosition)
{
    if (state_ == PlaybackState::Playing) {
        output_.Stop();
    }

    CloseFile();
    state_ = PlaybackState::Stopped;

    if (resetPosition) {
        positionBytes_ = 0;
    }
}

void AudioEngine::SetError(
    AudioEngineError error,
    int nativeCode)
{
    lastError_ = error;
    lastNativeCode_ = nativeCode;
}

PlaybackStepResult AudioEngine::FailPlayback(
    AudioEngineError error,
    int nativeCode)
{
    SetError(error, nativeCode);
    StopInternal(true);
    return PlaybackStepResult::Error;
}

bool AudioEngine::Start(const Sample& sample)
{
    StopInternal(true);
    stopRequested_.store(false);
    SetError(AudioEngineError::None);
    info_ = {};

    const WavReadResult wavResult =
        wavReader_.ReadHeaderDetailed(
            sample.path,
            info_);

    if (!wavResult) {
        SetError(
            wavResult.error == WavReadError::OpenFailed
                ? AudioEngineError::WavOpenFailed
                : AudioEngineError::InvalidWav,
            wavResult.nativeCode);
        return false;
    }

    if (info_.dataOffset > LONG_MAX) {
        SetError(AudioEngineError::FileSeekFailed);
        return false;
    }

    file_ = fopen(sample.path.c_str(), "rb");

    if (file_ == nullptr) {
        SetError(
            AudioEngineError::FileOpenFailed,
            errno);
        return false;
    }

    if (fseek(
            file_,
            static_cast<long>(info_.dataOffset),
            SEEK_SET) != 0) {
        const int nativeCode = errno;
        CloseFile();
        SetError(
            AudioEngineError::FileSeekFailed,
            nativeCode);
        return false;
    }

    if (!output_.Configure(info_)) {
        CloseFile();
        SetError(
            AudioEngineError::OutputConfigureFailed);
        return false;
    }

    selectedSample_ = sample;
    hasSelectedSample_ = true;
    positionBytes_ = 0;
    state_ = PlaybackState::Playing;
    return true;
}

PlaybackStepResult AudioEngine::ProcessBlock()
{
    if (stopRequested_.exchange(false)) {
        StopInternal(true);
        return PlaybackStepResult::Stopped;
    }

    if (state_ != PlaybackState::Playing) {
        return PlaybackStepResult::Idle;
    }

    if (file_ == nullptr ||
        positionBytes_ > info_.dataSize) {
        return FailPlayback(
            AudioEngineError::InvalidState);
    }

    const uint32_t remaining =
        info_.dataSize - positionBytes_;

    if (remaining == 0) {
        StopInternal(false);
        return PlaybackStepResult::Finished;
    }

    const size_t requested = std::min(
        buffer_.size(),
        static_cast<size_t>(remaining)
    );

    const size_t bytesRead = fread(
        buffer_.data(), 1, requested, file_);

    if (bytesRead != requested) {
        return FailPlayback(
            AudioEngineError::FileReadFailed,
            ferror(file_) ? errno : 0);
    }

    if (!output_.Write(buffer_.data(), bytesRead)) {
        return FailPlayback(
            AudioEngineError::OutputWriteFailed);
    }

    positionBytes_ += static_cast<uint32_t>(bytesRead);

    if (positionBytes_ == info_.dataSize) {
        output_.Finish();
        CloseFile();
        state_ = PlaybackState::Stopped;
        return PlaybackStepResult::Finished;
    }

    return PlaybackStepResult::Playing;
}

bool AudioEngine::Pause()
{
    if (state_ != PlaybackState::Playing) {
        return false;
    }

    output_.Stop();
    state_ = PlaybackState::Paused;
    return true;
}

bool AudioEngine::Resume()
{
    if (state_ != PlaybackState::Paused ||
        file_ == nullptr) {
        return false;
    }

    if (!output_.Configure(info_)) {
        SetError(
            AudioEngineError::OutputConfigureFailed);
        StopInternal(true);
        return false;
    }

    state_ = PlaybackState::Playing;
    return true;
}

void AudioEngine::Stop()
{
    stopRequested_.store(false);
    StopInternal(true);
}

void AudioEngine::RequestStop()
{
    stopRequested_.store(true);
}

bool AudioEngine::Restart()
{
    if (!hasSelectedSample_) {
        return false;
    }

    return Start(selectedSample_);
}

bool AudioEngine::Play(const Sample& sample)
{
    if (!Start(sample)) {
        return false;
    }

    while (state_ == PlaybackState::Playing) {
        const PlaybackStepResult result = ProcessBlock();

        if (result == PlaybackStepResult::Error ||
            result == PlaybackStepResult::Stopped) {
            return false;
        }
    }

    return positionBytes_ == info_.dataSize;
}

PlaybackState AudioEngine::GetState() const
{
    return state_;
}

AudioEngineError AudioEngine::GetLastError() const
{
    return lastError_;
}

int AudioEngine::GetLastNativeCode() const
{
    return lastNativeCode_;
}

uint32_t AudioEngine::GetPositionBytes() const
{
    return positionBytes_;
}

uint32_t AudioEngine::GetDurationBytes() const
{
    return info_.dataSize;
}

uint32_t AudioEngine::BytesToMs(uint32_t bytes) const
{
    const uint32_t bytesPerFrame =
        static_cast<uint32_t>(info_.channels) *
        (static_cast<uint32_t>(info_.bitsPerSample) / 8U);

    if (bytesPerFrame == 0 || info_.sampleRate == 0) {
        return 0;
    }

    const uint64_t bytesPerSecond =
        static_cast<uint64_t>(info_.sampleRate) *
        bytesPerFrame;

    return static_cast<uint32_t>(
        static_cast<uint64_t>(bytes) * 1000U /
        bytesPerSecond);
}

uint32_t AudioEngine::GetPositionMs() const
{
    return BytesToMs(positionBytes_);
}

uint32_t AudioEngine::GetDurationMs() const
{
    return BytesToMs(info_.dataSize);
}
