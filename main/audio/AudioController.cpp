#include "audio/AudioController.hpp"

#include "diagnostics/SystemMonitor.hpp"
#include "diagnostics/TaskWatchdog.hpp"
#include <cstdio>
#include "audio/WavReader.hpp"
#include "esp_log.h"

namespace {

const char* TAG = "AudioSampler";

}

AudioController::AudioController(
    AudioEngine& engine,
    PcmGainAudioOutput& pcmGain,
    PlaybackRateAudioOutput& playbackRate,
    ES8388Codec& codec,
    DisplayController& display,
    ErrorStorage& errors,
    SystemStatus& systemStatus,
    SdCardManager& sdCard,
    SettingsStorage& settings,
    QueueHandle_t commandQueue)
    : engine_(engine),
      pcmGain_(pcmGain),
      playbackRate_(playbackRate),
      codec_(codec),
      display_(display),
      errors_(errors),
      systemStatus_(systemStatus),
      sdCard_(sdCard),
      settings_(settings),
      commandQueue_(commandQueue),
      volume_(codec.GetVolume())
{
}

bool AudioController::Init()
{
    if (!commandQueue_) {
        return false;
    }

    ESP_LOGI(
        TAG,
        "VOLUME READY: %u%%",
        static_cast<unsigned>(volume_.GetPercent()));

    pcmGain_.SetGain(1.0f);
    pcmGain_.SetSilenced(
        volume_.IsMuted() ||
        volume_.GetPercent() == 0);
    playbackRate_.SetSemitones(
        pitch_.GetSemitones());

    return LoadSamples();
}

bool AudioController::LoadSamples()
{
    bool success = true;
    success =
        RegisterSample(
            1, "KICK", "/sdcard/pad1.wav") &&
        success;
    success =
        RegisterSample(
            2, "SNARE", "/sdcard/pad2.wav") &&
        success;
    success =
        RegisterSample(
            3, "HIHAT", "/sdcard/pad3.wav") &&
        success;
    success =
        RegisterSample(
            4, "CLAP", "/sdcard/pad4.wav") &&
        success;
    success =
        RegisterSample(
            5, "LOOP", "/sdcard/pad5.wav") &&
        success;

    return success;
}

bool AudioController::RegisterSample(
    uint8_t padId,
    const char* name,
    const char* path)
{
    Sample sample{padId, name, path};
    WavReader reader;
    WavInfo info{};

    const WavReadResult result =
        reader.ReadHeaderDetailed(sample.path, info);

    if (!result) {
        ErrorCode code = ErrorCode::InvalidWav;
        ErrorDomain domain = ErrorDomain::Audio;

        if (result.error == WavReadError::OpenFailed) {
            code = ErrorCode::SampleMissing;
            domain = ErrorDomain::Storage;
        } else if (
            result.error ==
                WavReadError::UnsupportedEncoding ||
            result.error ==
                WavReadError::UnsupportedChannels ||
            result.error ==
                WavReadError::UnsupportedSampleRate ||
            result.error ==
                WavReadError::UnsupportedBitsPerSample) {
            code = ErrorCode::UnsupportedAudioFormat;
        }

        errors_.Report(
            code,
            domain,
            ErrorSeverity::Warning,
            result.nativeCode,
            sample.padId,
            xTaskGetTickCount());

        ESP_LOGW(
            TAG,
            "No valid WAV for PAD %u: %s",
            static_cast<unsigned>(sample.padId),
            sample.path.c_str());
        return true;
    }

    // The hardware output currently accepts stereo PCM only.
    // Keep mono parsing available to host users of WavReader,
    // but do not register an unsupported hardware sample.
    if (info.channels != 2) {
        errors_.Report(
            ErrorCode::UnsupportedAudioFormat,
            ErrorDomain::Audio,
            ErrorSeverity::Warning,
            0,
            sample.padId,
            xTaskGetTickCount());
        ESP_LOGW(
            TAG,
            "PAD %u requires stereo PCM",
            static_cast<unsigned>(sample.padId));
        return true;
    }

    if (sampleManager_.AssignSample(sample)) {
        ClearSampleErrors(sample.padId);
        return true;
    }

    ESP_LOGE(
        TAG,
        "Cannot assign PAD %u",
        static_cast<unsigned>(sample.padId));
    return false;
}

void AudioController::ClearSampleErrors(uint8_t padId)
{
    errors_.Clear(ErrorCode::SampleMissing, padId);
    errors_.Clear(ErrorCode::InvalidWav, padId);
    errors_.Clear(
        ErrorCode::UnsupportedAudioFormat,
        padId);
    errors_.Clear(ErrorCode::SdReadFailed, padId);
    errors_.Clear(
        ErrorCode::I2sConfigureFailed,
        padId);
    errors_.Clear(ErrorCode::I2sWriteFailed, padId);
}

void AudioController::ReportPlaybackError(
    uint8_t padId)
{
    ErrorCode code = ErrorCode::I2sWriteFailed;
    ErrorDomain domain = ErrorDomain::Audio;

    switch (engine_.GetLastError()) {
        case AudioEngineError::WavOpenFailed:
            code = ErrorCode::SdReadFailed;
            domain = ErrorDomain::Storage;
            break;

        case AudioEngineError::InvalidWav:
            code = ErrorCode::InvalidWav;
            break;

        case AudioEngineError::FileOpenFailed:
        case AudioEngineError::FileSeekFailed:
        case AudioEngineError::FileReadFailed:
            code = ErrorCode::SdReadFailed;
            domain = ErrorDomain::Storage;
            break;

        case AudioEngineError::OutputConfigureFailed:
            code = ErrorCode::I2sConfigureFailed;
            domain = ErrorDomain::I2s;
            break;

        case AudioEngineError::OutputWriteFailed:
        case AudioEngineError::InvalidState:
            code = ErrorCode::I2sWriteFailed;
            domain = ErrorDomain::I2s;
            break;

        case AudioEngineError::None:
            return;
    }

    errors_.Report(
        code,
        domain,
        ErrorSeverity::Recoverable,
        engine_.GetLastNativeCode(),
        padId,
        xTaskGetTickCount());

    if (code == ErrorCode::SdReadFailed) {
        systemStatus_.SetState(
            SystemState::Recovering);
        nextStorageRetry_ = 0;
    }
}

bool AudioController::TryRecoverStorage(
    TickType_t now)
{
    if (nextStorageRetry_ != 0 &&
        static_cast<int32_t>(
            now - nextStorageRetry_) < 0) {
        return false;
    }

    engine_.Stop();
    selectedSample_ = nullptr;
    sampleManager_.ClearAll();

    if (sdCard_.IsMounted()) {
        sdCard_.Unmount();
    }

    const esp_err_t err = sdCard_.Mount();

    if (err != ESP_OK) {
        errors_.Report(
            ErrorCode::SdMountFailed,
            ErrorDomain::Storage,
            ErrorSeverity::Recoverable,
            err,
            0,
            now);
        systemStatus_.SetState(
            SystemState::Recovering);
        ESP_LOGW(
            TAG,
            "SD recovery failed; retry in %lu ms",
            static_cast<unsigned long>(
                storageRetryDelayMs_));

        nextStorageRetry_ =
            now +
            pdMS_TO_TICKS(storageRetryDelayMs_);
        storageRetryDelayMs_ =
            storageRetryDelayMs_ >= 2500
                ? 5000
                : storageRetryDelayMs_ * 2;
        return false;
    }

    errors_.Clear(ErrorCode::SdMountFailed);
    errors_.Clear(ErrorCode::SdReadFailed);
    storageRetryDelayMs_ = 1000;
    nextStorageRetry_ = 0;

    const bool loaded = LoadSamples();
    RefreshSystemState();
    ESP_LOGI(TAG, "SD storage recovered");
    return loaded;
}

void AudioController::RefreshSystemState() const
{
    if (systemStatus_.GetState() ==
            SystemState::Fatal) {
        return;
    }

    systemStatus_.SetState(
        errors_.GetActiveCount() == 0
            ? SystemState::Ready
            : SystemState::Degraded);
}

float AudioController::GainForPad(uint8_t padId)
{
    return padId == 3 ? 1.5f : 1.0f;
}

void AudioController::ProcessCommand(
    const AudioCommand& command)
{
    switch (command.type) {
        case AudioCommandType::SelectSample:
        case AudioCommandType::PlayPause:
        case AudioCommandType::Stop:
        case AudioCommandType::Restart:
            HandlePlaybackCommand(command);
            break;

        case AudioCommandType::VolumeUp:
        case AudioCommandType::VolumeDown:
        case AudioCommandType::ToggleMute:
            HandleVolumeCommand(command);
            break;

        case AudioCommandType::PitchUp:
        case AudioCommandType::PitchDown:
        case AudioCommandType::ResetPitch:
            HandlePitchCommand(command);
            break;
    }

    PublishDisplay();
    lastDisplayPublish_ = xTaskGetTickCount();
}

void AudioController::HandlePlaybackCommand(
    const AudioCommand& command)
{
    switch (command.type) {
        case AudioCommandType::SelectSample: {
            const Sample* sample =
                sampleManager_.GetSample(command.padId);

            if (!sample) {
                ESP_LOGW(
                    TAG,
                    "No sample assigned to PAD %u",
                    static_cast<unsigned>(command.padId));
                return;
            }

            selectedSample_ = sample;

            ESP_LOGI(
                TAG,
                "PLAY PAD %u: %s",
                static_cast<unsigned>(command.padId),
                selectedSample_->name.c_str());

            pcmGain_.SetGain(
                GainForPad(selectedSample_->padId));

            if (!engine_.Start(*selectedSample_)) {
                ReportPlaybackError(
                    selectedSample_->padId);
                ESP_LOGE(
                    TAG,
                    "Cannot start PAD %u",
                    static_cast<unsigned>(command.padId));
            } else {
                ClearSampleErrors(
                    selectedSample_->padId);
            }
            return;
        }

        case AudioCommandType::PlayPause:
            if (engine_.GetState() ==
                PlaybackState::Playing) {
                if (engine_.Pause()) {
                    ESP_LOGI(TAG, "Playback paused");
                }
            } else if (
                engine_.GetState() ==
                    PlaybackState::Paused) {
                playbackRate_.
                    PreservePositionOnNextConfigure();

                if (engine_.Resume()) {
                    ClearSampleErrors(
                        selectedSample_->padId);
                    ESP_LOGI(TAG, "Playback resumed");
                } else {
                    ReportPlaybackError(
                        selectedSample_->padId);
                    ESP_LOGE(TAG, "Resume failed");
                }
            } else if (!selectedSample_) {
                ESP_LOGW(
                    TAG,
                    "Play ignored: no sample selected");
            } else {
                pcmGain_.SetGain(
                    GainForPad(selectedSample_->padId));

                if (!engine_.Restart()) {
                    ReportPlaybackError(
                        selectedSample_->padId);
                    ESP_LOGE(TAG, "Play failed");
                } else {
                    ClearSampleErrors(
                        selectedSample_->padId);
                }
            }
            return;

        case AudioCommandType::Stop:
            engine_.Stop();
            ESP_LOGI(TAG, "Playback stopped");
            return;

        case AudioCommandType::Restart:
            if (!selectedSample_) {
                ESP_LOGW(
                    TAG,
                    "Restart ignored: no sample selected");
            } else {
                pcmGain_.SetGain(
                    GainForPad(selectedSample_->padId));

                if (engine_.Restart()) {
                    ClearSampleErrors(
                        selectedSample_->padId);
                    ESP_LOGI(TAG, "Playback restarted");
                } else {
                    ReportPlaybackError(
                        selectedSample_->padId);
                    ESP_LOGE(TAG, "Restart failed");
                }
            }
            return;

        default:
            return;
    }
}

void AudioController::HandleVolumeCommand(
    const AudioCommand& command)
{
    if (command.type == AudioCommandType::ToggleMute) {
        VolumeControl next = volume_;
        next.ToggleMute();

        const esp_err_t err =
            codec_.SetMuted(next.IsMuted());

        if (err == ESP_OK) {
            volume_ = next;
            pcmGain_.SetSilenced(
                volume_.IsMuted() ||
                volume_.GetPercent() == 0);
            ESP_LOGI(
                TAG,
                "VOLUME: %s (level %u%%)",
                volume_.IsMuted()
                    ? "MUTED"
                    : "UNMUTED",
                static_cast<unsigned>(
                    volume_.GetPercent()));
        } else {
            ESP_LOGE(
                TAG,
                "Mute update failed: %s",
                esp_err_to_name(err));
        }
        return;
    }

    VolumeControl next = volume_;
    const bool changed =
        command.type == AudioCommandType::VolumeUp
            ? next.Increase(5)
            : next.Decrease(5);

    if (!changed) {
        return;
    }

    const esp_err_t err =
        codec_.SetVolume(next.GetPercent());

    if (err == ESP_OK) {
        volume_ = next;
        pcmGain_.SetSilenced(
            volume_.IsMuted() ||
            volume_.GetPercent() == 0);
        ESP_LOGI(
            TAG,
            "VOLUME: %u%%",
            static_cast<unsigned>(
                volume_.GetPercent()));

        if (!settings_.RequestVolumeSave(
                volume_.GetPercent())) {
            errors_.Report(
                ErrorCode::SettingsWriteFailed,
                ErrorDomain::Application,
                ErrorSeverity::Warning,
                ESP_ERR_INVALID_STATE,
                0,
                xTaskGetTickCount());
        }
    } else {
        ESP_LOGE(
            TAG,
            "Volume update failed: %s",
            esp_err_to_name(err));
    }
}

void AudioController::HandlePitchCommand(
    const AudioCommand& command)
{
    if (command.type == AudioCommandType::ResetPitch) {
        if (pitch_.Reset()) {
            playbackRate_.SetSemitones(0);
            ESP_LOGI(TAG, "PITCH: 0 ST (reset)");
        }
        return;
    }

    PitchControl next = pitch_;
    const bool changed =
        command.type == AudioCommandType::PitchUp
            ? next.Increase()
            : next.Decrease();

    if (!changed) {
        return;
    }

    pitch_ = next;
    playbackRate_.SetSemitones(
        pitch_.GetSemitones());

    ESP_LOGI(
        TAG,
        "PITCH: %+d ST (rate %.4f)",
        static_cast<int>(
            pitch_.GetSemitones()),
        static_cast<double>(
            playbackRate_.GetRate()));
}

DisplayState AudioController::BuildDisplayState() const
{
    DisplayState state{};

    const bool storageRecovering =
        errors_.IsActive(ErrorCode::SdMountFailed) ||
        errors_.IsActive(ErrorCode::SdReadFailed);

    if (systemStatus_.GetState() !=
            SystemState::Fatal &&
        !storageRecovering) {
        RefreshSystemState();
    }

    state.systemState = systemStatus_.GetState();
    state.playback = engine_.GetState();
    const uint32_t sourcePositionMs =
        engine_.GetPositionMs();
    const uint32_t sourceDurationMs =
        engine_.GetDurationMs();
    const uint32_t outputPositionMs =
        engine_.GetState() == PlaybackState::Stopped &&
                sourcePositionMs == 0
            ? 0
            : playbackRate_.GetOutputPositionMs();
    const float rate = playbackRate_.GetRate();
    const uint32_t remainingSourceMs =
        sourcePositionMs < sourceDurationMs
            ? sourceDurationMs - sourcePositionMs
            : 0;
    const uint32_t remainingOutputMs =
        rate > 0.0f
            ? static_cast<uint32_t>(
                  static_cast<float>(
                      remainingSourceMs) /
                  rate)
            : remainingSourceMs;

    state.positionMs = outputPositionMs;
    state.durationMs =
        outputPositionMs + remainingOutputMs;
    state.volumePercent = volume_.GetPercent();
    state.muted = volume_.IsMuted();
    state.pitchSemitones = pitch_.GetSemitones();

    ErrorInfo activeError{};

    if (errors_.GetMostSevere(activeError)) {
        state.activeError = activeError.code;
    }

    const size_t activeErrorCount =
        errors_.GetActiveCount();
    state.activeErrorCount = static_cast<uint8_t>(
        activeErrorCount > 255U
            ? 255U
            : activeErrorCount);

    if (selectedSample_) {
        state.padId = selectedSample_->padId;
        std::snprintf(
            state.sampleName,
            sizeof(state.sampleName),
            "%s",
            selectedSample_->name.c_str());
    }

    return state;
}

void AudioController::PublishDisplay()
{
    display_.Publish(BuildDisplayState());
}

void AudioController::Run()
{
    const bool watchdogRegistered =
        TaskWatchdog::RegisterCurrent(
            errors_,
            SystemMonitor::AudioTask);

    PublishDisplay();

    while (true) {
        if (watchdogRegistered) {
            TaskWatchdog::Reset();
        }

        AudioCommand command{};
        const bool storageRecovering =
            errors_.IsActive(
                ErrorCode::SdMountFailed) ||
            errors_.IsActive(
                ErrorCode::SdReadFailed);
        const TickType_t wait =
            engine_.GetState() == PlaybackState::Playing
                ? 0
                : storageRecovering
                    ? pdMS_TO_TICKS(1000)
                    : pdMS_TO_TICKS(1000);

        if (xQueueReceive(
                commandQueue_,
                &command,
                wait) == pdTRUE) {
            ProcessCommand(command);
            continue;
        }

        if (engine_.GetState() !=
                PlaybackState::Playing) {
            if (storageRecovering) {
                TryRecoverStorage(
                    xTaskGetTickCount());
                PublishDisplay();
            }
            continue;
        }

        const PlaybackStepResult result =
            engine_.ProcessBlock();

        if (result == PlaybackStepResult::Finished) {
            ESP_LOGI(TAG, "Playback finished");
            PublishDisplay();
        } else if (
            result == PlaybackStepResult::Error) {
            if (selectedSample_) {
                ReportPlaybackError(
                    selectedSample_->padId);
            }
            ESP_LOGE(TAG, "Playback failed");
            PublishDisplay();
        }

        const TickType_t now = xTaskGetTickCount();

        if (engine_.GetState() ==
                PlaybackState::Playing &&
            now - lastDisplayPublish_ >=
                pdMS_TO_TICKS(500)) {
            PublishDisplay();
            lastDisplayPublish_ = now;
        }
    }
}
