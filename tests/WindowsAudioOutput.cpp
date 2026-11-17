
#include "WindowsAudioOutput.hpp"

#include <iostream>
#include <limits>

namespace {
constexpr size_t kMaxPcmBytes = 64 * 1024 * 1024;
}

void WindowsAudioOutput::PrepareNewPlayback()
{
    // Call only after the previous worker has finished.
    cancelRequested_.store(false);
    pauseRequested_.store(false);
    lastSuccess_.store(false);

    pcmBuffer_.clear();
    configured_ = false;
}

bool WindowsAudioOutput::Configure(const WavInfo& info)
{
    configured_ = false;
    pcmBuffer_.clear();

    if (cancelRequested_.load()) {
        return false;
    }

    if (info.bitsPerSample != 16 ||
        (info.channels != 1 && info.channels != 2) ||
        (info.sampleRate != 44100 &&
         info.sampleRate != 48000)) {

        std::cerr << "Unsupported WAV format\n";
        return false;
    }

    format_ = {};
    format_.wFormatTag = WAVE_FORMAT_PCM;
    format_.nChannels = info.channels;
    format_.nSamplesPerSec = info.sampleRate;
    format_.wBitsPerSample = 16;

    format_.nBlockAlign =
        static_cast<WORD>(info.channels * 2);

    format_.nAvgBytesPerSec =
        info.sampleRate * format_.nBlockAlign;

    if (info.dataSize > kMaxPcmBytes) {
        std::cerr << "Audio file too large\n";
        return false;
    }

    pcmBuffer_.reserve(info.dataSize);
    configured_ = true;
    return true;
}

bool WindowsAudioOutput::Write(
    const uint8_t* data,
    size_t size)
{
    if (!configured_ || cancelRequested_.load() ||
        !data || size == 0) {
        return false;
    }

    if (pcmBuffer_.size() > kMaxPcmBytes ||
        size > kMaxPcmBytes - pcmBuffer_.size()) {
        std::cerr << "PCM memory limit reached\n";
        return false;
    }

    pcmBuffer_.insert(
        pcmBuffer_.end(),
        data,
        data + size
    );

    return !cancelRequested_.load();
}

bool WindowsAudioOutput::PausePlayback()
{
    std::lock_guard<std::mutex> lock(deviceMutex_);

    if (cancelRequested_.load()) {
        return false;
    }

    if (device_ != nullptr) {
        if (waveOutPause(device_) != MMSYSERR_NOERROR) {
            return false;
        }
    }

    // Also works if the WAV is still being prepared.
    pauseRequested_.store(true);
    return true;
}

bool WindowsAudioOutput::ResumePlayback()
{
    std::lock_guard<std::mutex> lock(deviceMutex_);

    if (cancelRequested_.load()) {
        return false;
    }

    if (device_ != nullptr) {
        if (waveOutRestart(device_) != MMSYSERR_NOERROR) {
            return false;
        }
    }

    pauseRequested_.store(false);
    return true;
}

void WindowsAudioOutput::CancelPlayback()
{
    cancelRequested_.store(true);

    std::lock_guard<std::mutex> lock(deviceMutex_);

    if (device_ != nullptr) {
        waveOutReset(device_);
    }

    pauseRequested_.store(false);
}

bool WindowsAudioOutput::IsPaused() const
{
    return pauseRequested_.load();
}

bool WindowsAudioOutput::WasSuccessful() const
{
    return lastSuccess_.load();
}

void WindowsAudioOutput::Stop()
{
    if (!configured_) {
        return;
    }

    configured_ = false;
    lastSuccess_.store(false);

    if (cancelRequested_.load() || pcmBuffer_.empty()) {
        pcmBuffer_.clear();
        return;
    }

    // An event signals completion of the audio buffer.
    HANDLE completedEvent = CreateEventW(
        nullptr, FALSE, FALSE, nullptr);

    if (!completedEvent) {
        std::cerr << "Cannot create playback event\n";
        pcmBuffer_.clear();
        return;
    }

    HWAVEOUT localDevice = nullptr;

    MMRESULT result = waveOutOpen(
        &localDevice,
        WAVE_MAPPER,
        &format_,
        reinterpret_cast<DWORD_PTR>(completedEvent),
        0,
        CALLBACK_EVENT
    );

    if (result != MMSYSERR_NOERROR) {
        std::cerr << "waveOutOpen failed: "
                  << result << "\n";
        CloseHandle(completedEvent);
        pcmBuffer_.clear();
        return;
    }

    WAVEHDR header{};
    header.lpData =
        reinterpret_cast<LPSTR>(pcmBuffer_.data());

    header.dwBufferLength =
        static_cast<DWORD>(pcmBuffer_.size());

    bool prepared = false;
    bool submitted = false;

    {
        std::lock_guard<std::mutex> lock(deviceMutex_);

        device_ = localDevice;

        if (!cancelRequested_.load()) {
            // Honor a pause pressed during preparation.
            if (pauseRequested_.load()) {
                waveOutPause(localDevice);
            }

            result = waveOutPrepareHeader(
                localDevice, &header, sizeof(header));

            if (result == MMSYSERR_NOERROR) {
                prepared = true;

                result = waveOutWrite(
                    localDevice, &header, sizeof(header));

                submitted = (result == MMSYSERR_NOERROR);
            }
        }
    }

    if (submitted) {
        while ((header.dwFlags & WHDR_DONE) == 0) {
            // CancelPlayback() uses waveOutReset(),
            // which returns the pending buffer.
            WaitForSingleObject(completedEvent, 100);
        }
    }

    {
        std::lock_guard<std::mutex> lock(deviceMutex_);

        if (prepared) {
            waveOutUnprepareHeader(
                localDevice, &header, sizeof(header));
        }

        waveOutClose(localDevice);
        device_ = nullptr;
    }

    if (!cancelRequested_.load() && submitted) {
        lastSuccess_.store(true);
    } else if (!cancelRequested_.load()) {
        std::cerr << "Audio playback failed\n";
    }

    CloseHandle(completedEvent);
    pcmBuffer_.clear();
}
