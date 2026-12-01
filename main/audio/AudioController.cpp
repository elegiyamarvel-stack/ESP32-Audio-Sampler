#include "audio/AudioController.hpp"

#include <cstdio>
#include <string>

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
    QueueHandle_t commandQueue)
    : engine_(engine),
      pcmGain_(pcmGain),
      playbackRate_(playbackRate),
      codec_(codec),
      display_(display),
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

    if (!reader.ReadHeader(sample.path, info)) {
        const std::string alternatePath =
            sample.path + ".wav";

        if (reader.ReadHeader(alternatePath, info)) {
            sample.path = alternatePath;
        } else {
            ESP_LOGW(
                TAG,
                "No valid WAV for PAD %u",
                static_cast<unsigned>(sample.padId));
        }
    }

    if (sampleManager_.AssignSample(sample)) {
        return true;
    }

    ESP_LOGE(
        TAG,
        "Cannot assign PAD %u",
        static_cast<unsigned>(sample.padId));
    return false;
}

float AudioController::GainForPad(uint8_t padId)
{
    return padId == 3 ? 1.5f : 1.0f;
}

void AudioController::ProcessCommand(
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
                break;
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
                ESP_LOGE(
                    TAG,
                    "Cannot start PAD %u",
                    static_cast<unsigned>(command.padId));
            }
            break;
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
                if (engine_.Resume()) {
                    ESP_LOGI(TAG, "Playback resumed");
                } else {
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
                    ESP_LOGE(TAG, "Play failed");
                }
            }
            break;

        case AudioCommandType::Stop:
            engine_.Stop();
            ESP_LOGI(TAG, "Playback stopped");
            break;

        case AudioCommandType::Restart:
            if (!selectedSample_) {
                ESP_LOGW(
                    TAG,
                    "Restart ignored: no sample selected");
            } else {
                pcmGain_.SetGain(
                    GainForPad(selectedSample_->padId));

                if (engine_.Restart()) {
                    ESP_LOGI(TAG, "Playback restarted");
                } else {
                    ESP_LOGE(TAG, "Restart failed");
                }
            }
            break;

        case AudioCommandType::VolumeUp:
        case AudioCommandType::VolumeDown: {
            VolumeControl next = volume_;
            const bool changed =
                command.type ==
                    AudioCommandType::VolumeUp
                ? next.Increase(5)
                : next.Decrease(5);

            if (!changed) {
                break;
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
            } else {
                ESP_LOGE(
                    TAG,
                    "Volume update failed: %s",
                    esp_err_to_name(err));
            }
            break;
        }

        case AudioCommandType::ToggleMute: {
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
                    "VOLUME: %s (%u%% saved)",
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
            break;
        }

        case AudioCommandType::PitchUp:
        case AudioCommandType::PitchDown: {
            PitchControl next = pitch_;
            const bool changed =
                command.type ==
                    AudioCommandType::PitchUp
                ? next.Increase()
                : next.Decrease();

            if (!changed) {
                break;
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
            break;
        }

        case AudioCommandType::ResetPitch:
            if (pitch_.Reset()) {
                playbackRate_.SetSemitones(0);
                ESP_LOGI(TAG, "PITCH: 0 ST (reset)");
            }
            break;
    }

    PublishDisplay();
    lastDisplayPublish_ = xTaskGetTickCount();
}

void AudioController::PublishDisplay()
{
    DisplayState state{};
    state.playback = engine_.GetState();
    state.positionMs = engine_.GetPositionMs();
    state.durationMs = engine_.GetDurationMs();
    state.volumePercent = volume_.GetPercent();
    state.muted = volume_.IsMuted();
    state.pitchSemitones = pitch_.GetSemitones();

    if (selectedSample_) {
        state.padId = selectedSample_->padId;
        std::snprintf(
            state.sampleName,
            sizeof(state.sampleName),
            "%s",
            selectedSample_->name.c_str());
    }

    display_.Publish(state);
}

void AudioController::Run()
{
    PublishDisplay();

    while (true) {
        AudioCommand command{};
        const TickType_t wait =
            engine_.GetState() == PlaybackState::Playing
                ? 0
                : portMAX_DELAY;

        if (xQueueReceive(
                commandQueue_,
                &command,
                wait) == pdTRUE) {
            ProcessCommand(command);
            continue;
        }

        const PlaybackStepResult result =
            engine_.ProcessBlock();

        if (result == PlaybackStepResult::Finished) {
            ESP_LOGI(TAG, "Playback finished");
            PublishDisplay();
        } else if (
            result == PlaybackStepResult::Error) {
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
