
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

#include <windows.h>
#include <mmsystem.h>

#include "audio/IAudioOutput.hpp"

class WindowsAudioOutput : public IAudioOutput {
public:
    WindowsAudioOutput() = default;
    ~WindowsAudioOutput() override = default;

    bool Configure(const WavInfo& info) override;
    bool Write(const uint8_t* data, size_t size) override;
    void Stop() override;

    // New playback controls
    void PrepareNewPlayback();

    bool PausePlayback();
    bool ResumePlayback();
    void CancelPlayback();

    bool IsPaused() const;
    bool WasSuccessful() const;

private:
    WAVEFORMATEX format_{};
    std::vector<uint8_t> pcmBuffer_;

    mutable std::mutex deviceMutex_;
    HWAVEOUT device_ = nullptr;

    std::atomic<bool> cancelRequested_{false};
    std::atomic<bool> pauseRequested_{false};
    std::atomic<bool> lastSuccess_{false};

    bool configured_ = false;
};
