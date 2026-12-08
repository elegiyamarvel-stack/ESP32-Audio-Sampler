#include "display/DisplayController.hpp"

#include <cstdio>

#include "display/DisplayTime.hpp"
#include "diagnostics/SystemMonitor.hpp"
#include "diagnostics/TaskWatchdog.hpp"
#include "esp_log.h"

namespace {

const char* TAG = "AudioSampler";
constexpr uint32_t kRecoveryDelayMs = 5000;
constexpr uint32_t kMinimumRenderIntervalMs = 50;

const char* SystemStateText(SystemState state)
{
    switch (state) {
        case SystemState::Starting:
            return "SYSTEM STARTING";
        case SystemState::Ready:
            return "SYSTEM READY";
        case SystemState::Degraded:
            return "SYSTEM DEGRADED";
        case SystemState::Recovering:
            return "SYSTEM RECOVERING";
        case SystemState::Fatal:
            return "SYSTEM FATAL";
    }

    return "SYSTEM UNKNOWN";
}

const char* ErrorText(ErrorCode code)
{
    switch (code) {
        case ErrorCode::None:
            return "NO ERROR";
        case ErrorCode::QueueCreateFailed:
            return "QUEUE CREATE";
        case ErrorCode::MutexCreateFailed:
            return "MUTEX CREATE";
        case ErrorCode::TaskCreateFailed:
            return "TASK CREATE";
        case ErrorCode::ApplicationInitFailed:
            return "APP INIT";
        case ErrorCode::TaskWatchdogFailed:
            return "TASK WATCHDOG";
        case ErrorCode::LowTaskStack:
            return "LOW TASK STACK";
        case ErrorCode::LowHeap:
            return "LOW HEAP";
        case ErrorCode::UnexpectedReset:
            return "RESET DETECTED";
        case ErrorCode::SettingsInitFailed:
            return "SETTINGS INIT";
        case ErrorCode::SettingsReadFailed:
            return "SETTINGS READ";
        case ErrorCode::SettingsWriteFailed:
            return "SETTINGS WRITE";
        case ErrorCode::SdMountFailed:
            return "SD MOUNT";
        case ErrorCode::SdReadFailed:
            return "SD READ";
        case ErrorCode::SampleMissing:
            return "SAMPLE MISSING";
        case ErrorCode::InvalidWav:
            return "INVALID WAV";
        case ErrorCode::UnsupportedAudioFormat:
            return "AUDIO FORMAT";
        case ErrorCode::I2cBusInitFailed:
            return "I2C BUS";
        case ErrorCode::I2cLockTimeout:
            return "I2C LOCK";
        case ErrorCode::I2cTransferFailed:
            return "I2C TRANSFER";
        case ErrorCode::CodecInitFailed:
            return "CODEC INIT";
        case ErrorCode::CodecUpdateFailed:
            return "CODEC UPDATE";
        case ErrorCode::I2sInitFailed:
            return "I2S INIT";
        case ErrorCode::I2sConfigureFailed:
            return "I2S CONFIG";
        case ErrorCode::I2sWriteFailed:
            return "I2S WRITE";
        case ErrorCode::I2sStopFailed:
            return "I2S STOP";
        case ErrorCode::InputInitFailed:
            return "INPUT INIT";
        case ErrorCode::InputScanFailed:
            return "INPUT SCAN";
        case ErrorCode::CommandQueueFull:
            return "COMMAND QUEUE";
        case ErrorCode::DisplayInitFailed:
            return "DISPLAY INIT";
        case ErrorCode::DisplayUpdateFailed:
            return "DISPLAY UPDATE";
    }

    return "UNKNOWN ERROR";
}

}

DisplayController::DisplayController(
    DisplayManager& display,
    QueueHandle_t stateQueue,
    ErrorStorage& errors,
    SystemStatus& systemStatus,
    uint8_t primaryAddress,
    uint8_t secondaryAddress,
    uint32_t sclSpeedHz)
    : display_(display),
      stateQueue_(stateQueue),
      errors_(errors),
      systemStatus_(systemStatus),
      primaryAddress_(primaryAddress),
      secondaryAddress_(secondaryAddress),
      sclSpeedHz_(sclSpeedHz)
{
}

bool DisplayController::Start()
{
    if (!stateQueue_) {
        return false;
    }

    return xTaskCreate(
        TaskEntry,
        "DisplayTask",
        4096,
        this,
        3,
        &taskHandle_) == pdPASS;
}

TaskHandle_t DisplayController::GetTaskHandle() const
{
    return taskHandle_;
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
    const bool watchdogRegistered =
        TaskWatchdog::RegisterCurrent(
            errors_,
            SystemMonitor::DisplayTask);

    while (true) {
        if (watchdogRegistered) {
            TaskWatchdog::Reset();
        }

        DisplayState state{};
        const TickType_t wait =
            display_.IsReady()
                ? pdMS_TO_TICKS(
                      kMinimumRenderIntervalMs)
                : pdMS_TO_TICKS(500);
        const bool received =
            xQueueReceive(
                stateQueue_,
                &state,
                wait) == pdTRUE;

        if (received) {
            DisplayState newer{};

            while (xQueueReceive(
                       stateQueue_,
                       &newer,
                       0) == pdTRUE) {
                state = newer;
            }

            lastState_ = state;
            haveState_ = true;
            dirty_ = true;
        }

        if (!display_.IsReady()) {
            const TickType_t now =
                xTaskGetTickCount();

            if (nextRecovery_ != 0 &&
                static_cast<int32_t>(
                    now - nextRecovery_) < 0) {
                continue;
            }

            const esp_err_t err = TryInitialize();

            if (err != ESP_OK) {
                ReportError(
                    ErrorCode::DisplayInitFailed,
                    err);
                nextRecovery_ =
                    now +
                    pdMS_TO_TICKS(kRecoveryDelayMs);
                ESP_LOGW(
                    TAG,
                    "OLED recovery failed; retry in 5 s");
                continue;
            }

            nextRecovery_ = 0;
            ClearErrors();
            dirty_ = true;
            ESP_LOGI(TAG, "OLED recovered");
        }

        if (!haveState_) {
            continue;
        }

        if (!dirty_) {
            continue;
        }

        const TickType_t now = xTaskGetTickCount();

        if (lastRender_ != 0 &&
            now - lastRender_ <
                pdMS_TO_TICKS(
                    kMinimumRenderIntervalMs)) {
            continue;
        }

        const esp_err_t err = Render(lastState_);

        if (err != ESP_OK) {
            ReportError(
                ErrorCode::DisplayUpdateFailed,
                err);
            nextRecovery_ =
                xTaskGetTickCount() +
                pdMS_TO_TICKS(kRecoveryDelayMs);
            ESP_LOGW(
                TAG,
                "OLED update failed; recovery scheduled");
        } else {
            dirty_ = false;
            lastRender_ = now;
        }
    }
}

esp_err_t DisplayController::TryInitialize()
{
    esp_err_t err = display_.Init(
        primaryAddress_,
        sclSpeedHz_);

    if (err == ESP_OK) {
        return ESP_OK;
    }

    if (secondaryAddress_ == primaryAddress_) {
        return err;
    }

    return display_.Init(
        secondaryAddress_,
        sclSpeedHz_);
}

void DisplayController::ReportError(
    ErrorCode code,
    esp_err_t cause)
{
    errors_.Report(
        code,
        ErrorDomain::Display,
        ErrorSeverity::Warning,
        cause,
        0,
        xTaskGetTickCount());

    if (systemStatus_.GetState() !=
            SystemState::Fatal &&
        systemStatus_.GetState() !=
            SystemState::Recovering) {
        systemStatus_.SetState(
            SystemState::Degraded);
    }
}

void DisplayController::ClearErrors()
{
    errors_.Clear(ErrorCode::DisplayInitFailed);
    errors_.Clear(ErrorCode::DisplayUpdateFailed);
    RefreshSystemState();

    lastState_.systemState =
        systemStatus_.GetState();
    lastState_.activeError = ErrorCode::None;

    ErrorInfo activeError{};

    if (errors_.GetMostSevere(activeError)) {
        lastState_.activeError = activeError.code;
    }

    const size_t activeCount =
        errors_.GetActiveCount();
    lastState_.activeErrorCount =
        static_cast<uint8_t>(
            activeCount > 255U
                ? 255U
                : activeCount);
}

void DisplayController::RefreshSystemState()
{
    if (systemStatus_.GetState() ==
            SystemState::Fatal) {
        return;
    }

    if (errors_.IsActive(ErrorCode::SdMountFailed) ||
        errors_.IsActive(ErrorCode::SdReadFailed)) {
        systemStatus_.SetState(
            SystemState::Recovering);
        return;
    }

    systemStatus_.SetState(
        errors_.GetActiveCount() == 0
            ? SystemState::Ready
            : SystemState::Degraded);
}

esp_err_t DisplayController::Render(
    const DisplayState& state)
{
    char titleLine[22] = "AUDIO SAMPLER";
    char sampleLine[22] = "PAD --";
    char positionLine[22] = "00:00 / 00:00";
    char volumeLine[22] = "VOL 50%";
    char pitchLine[22] = "PITCH 0 ST";
    const char* stateText = "STOPPED";

    if (state.systemState == SystemState::Starting ||
        state.systemState == SystemState::Recovering ||
        state.systemState == SystemState::Fatal) {
        char errorCountLine[22] = {};
        std::snprintf(
            errorCountLine,
            sizeof(errorCountLine),
            "E%u ACTIVE %u",
            static_cast<unsigned>(state.activeError),
            static_cast<unsigned>(
                state.activeErrorCount));

        return display_.Show(
            "AUDIO SAMPLER",
            SystemStateText(state.systemState),
            ErrorText(state.activeError),
            errorCountLine);
    }

    if (state.systemState == SystemState::Degraded) {
        std::snprintf(
            titleLine,
            sizeof(titleLine),
            "SAMPLER E%u (%u)",
            static_cast<unsigned>(state.activeError),
            static_cast<unsigned>(
                state.activeErrorCount));
    }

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
            DisplayTime::WholeSeconds(
                state.positionMs);
        const uint32_t durationSeconds =
            DisplayTime::WholeSeconds(
                state.durationMs);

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
        titleLine,
        sampleLine,
        stateText,
        positionLine,
        volumeLine,
        pitchLine);
}
