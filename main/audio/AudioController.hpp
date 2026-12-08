#pragma once

#include "audio/AudioEngine.hpp"
#include "audio/PcmGainAudioOutput.hpp"
#include "display/DisplayController.hpp"
#include "diagnostics/ErrorStorage.hpp"
#include "diagnostics/SystemStatus.hpp"
#include "drivers/SdCardManager.hpp"
#include "drivers/SettingsStorage.hpp"
#include "audio/ES8388Codec.hpp"
#include "audio/PitchControl.hpp"
#include "audio/PlaybackRateAudioOutput.hpp"
#include "model/AudioCommand.hpp"
#include "model/DisplayState.hpp"
#include "model/SampleManager.hpp"
#include "audio/VolumeControl.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

class AudioController {
public:
    AudioController(
        AudioEngine& engine,
        PcmGainAudioOutput& pcmGain,
        PlaybackRateAudioOutput& playbackRate,
        ES8388Codec& codec,
        DisplayController& display,
        ErrorStorage& errors,
        SystemStatus& systemStatus,
        SdCardManager& sdCard,
        SettingsStorage& settings,
        QueueHandle_t commandQueue);

    bool Init();
    void Run();

private:
    static float GainForPad(uint8_t padId);

    bool RegisterSample(
        uint8_t padId,
        const char* name,
        const char* path);
    bool LoadSamples();
    bool TryRecoverStorage(TickType_t now);
    void RefreshSystemState() const;
    void ProcessCommand(const AudioCommand& command);
    void HandlePlaybackCommand(
        const AudioCommand& command);
    void HandleVolumeCommand(
        const AudioCommand& command);
    void HandlePitchCommand(
        const AudioCommand& command);
    DisplayState BuildDisplayState() const;
    void PublishDisplay();
    void ReportPlaybackError(uint8_t padId);
    void ClearSampleErrors(uint8_t padId);

    AudioEngine& engine_;
    PcmGainAudioOutput& pcmGain_;
    PlaybackRateAudioOutput& playbackRate_;
    ES8388Codec& codec_;
    DisplayController& display_;
    ErrorStorage& errors_;
    SystemStatus& systemStatus_;
    SdCardManager& sdCard_;
    SettingsStorage& settings_;
    QueueHandle_t commandQueue_;

    SampleManager sampleManager_;
    const Sample* selectedSample_ = nullptr;
    VolumeControl volume_;
    PitchControl pitch_;
    TickType_t lastDisplayPublish_ = 0;
    TickType_t nextStorageRetry_ = 0;
    uint32_t storageRetryDelayMs_ = 1000;
};
