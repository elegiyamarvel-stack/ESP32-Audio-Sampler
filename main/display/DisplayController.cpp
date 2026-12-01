#include "display/DisplayController.hpp"

#include <cstdio>

#include "esp_log.h"

namespace {

const char* TAG = "AudioSampler";

}

DisplayController::DisplayController(
    DisplayManager& display,
    QueueHandle_t stateQueue)
    : display_(display),
      stateQueue_(stateQueue)
{
}

bool DisplayController::Start()
{
    if (!display_.IsReady() || !stateQueue_) {
        return false;
    }

    return xTaskCreate(
        TaskEntry,
        "DisplayTask",
        4096,
        this,
        3,
        nullptr) == pdPASS;
}

void DisplayController::Publish(
    const DisplayState& state)
{
    if (stateQueue_) {
        xQueueOverwrite(stateQueue_, &state);
    }
}

void DisplayController::TaskEntry(void* argument)
{
    static_cast<DisplayController*>(argument)->Run();
    vTaskDelete(nullptr);
}

void DisplayController::Run()
{
    while (true) {
        DisplayState state{};

        if (xQueueReceive(
                stateQueue_,
                &state,
                portMAX_DELAY) != pdTRUE) {
            continue;
        }

        if (Render(state) != ESP_OK) {
            ESP_LOGW(TAG, "OLED updates disabled");
            return;
        }
    }
}

esp_err_t DisplayController::Render(
    const DisplayState& state)
{
    char sampleLine[22] = "PAD --";
    char positionLine[22] = "00:00 / 00:00";
    char volumeLine[22] = "VOL 95%";
    char pitchLine[22] = "PITCH 0 ST";
    const char* stateText = "STOPPED";

    if (state.padId != 0) {
        std::snprintf(
            sampleLine,
            sizeof(sampleLine),
            "PAD %02u %s",
            static_cast<unsigned>(state.padId),
            state.sampleName);
    }

    switch (state.playback) {
        case PlaybackState::Playing:
            stateText = "PLAYING";
            break;
        case PlaybackState::Paused:
            stateText = "PAUSED";
            break;
        case PlaybackState::Stopped:
            stateText = "STOPPED";
            break;
    }

    if (state.durationMs > 2000U) {
        const uint32_t positionSeconds =
            state.positionMs / 1000U;
        const uint32_t durationSeconds =
            (state.durationMs + 500U) / 1000U;

        std::snprintf(
            positionLine,
            sizeof(positionLine),
            "%02lu:%02lu / %02lu:%02lu",
            static_cast<unsigned long>(
                positionSeconds / 60U),
            static_cast<unsigned long>(
                positionSeconds % 60U),
            static_cast<unsigned long>(
                durationSeconds / 60U),
            static_cast<unsigned long>(
                durationSeconds % 60U));
    } else {
        positionLine[0] = '\0';
    }

    if (state.muted) {
        std::snprintf(
            volumeLine,
            sizeof(volumeLine),
            "VOL MUTE %u%%",
            static_cast<unsigned>(
                state.volumePercent));
    } else {
        std::snprintf(
            volumeLine,
            sizeof(volumeLine),
            "VOL %u%%",
            static_cast<unsigned>(
                state.volumePercent));
    }

    if (state.pitchSemitones == 0) {
        std::snprintf(
            pitchLine,
            sizeof(pitchLine),
            "PITCH 0 ST");
    } else {
        std::snprintf(
            pitchLine,
            sizeof(pitchLine),
            "PITCH %+03d ST",
            static_cast<int>(
                state.pitchSemitones));
    }

    return display_.Show(
        "AUDIO SAMPLER",
        sampleLine,
        stateText,
        positionLine,
        volumeLine,
        pitchLine);
}
