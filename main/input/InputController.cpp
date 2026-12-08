#include "input/InputController.hpp"

#include "diagnostics/SystemMonitor.hpp"
#include "diagnostics/TaskWatchdog.hpp"
#include "esp_log.h"

namespace {

const char* TAG = "AudioSampler";
constexpr TickType_t kI2cLockTimeout =
    pdMS_TO_TICKS(100);
constexpr uint32_t kReinitializeThreshold = 5;

void DelayWithWatchdog(
    uint32_t delayMs,
    bool watchdogRegistered)
{
    constexpr uint32_t kSliceMs = 500;

    while (delayMs != 0) {
        const uint32_t slice =
            delayMs > kSliceMs
                ? kSliceMs
                : delayMs;
        vTaskDelay(pdMS_TO_TICKS(slice));
        delayMs -= slice;

        if (watchdogRegistered) {
            TaskWatchdog::Reset();
        }
    }
}

}

InputController::InputController(
    i2c_master_bus_handle_t bus,
    SemaphoreHandle_t i2cMutex,
    ErrorStorage& errors,
    SystemStatus& systemStatus,
    QueueHandle_t commandQueue)
    : expander_(bus),
      scanner_(expander_),
      i2cMutex_(i2cMutex),
      errors_(errors),
      systemStatus_(systemStatus),
      commandQueue_(commandQueue)
{
}

esp_err_t InputController::Init(
    uint8_t address,
    uint32_t sclSpeedHz)
{
    address_ = address;

    if (!i2cMutex_ || !commandQueue_) {
        return ESP_ERR_INVALID_STATE;
    }

    if (xSemaphoreTake(
            i2cMutex_,
            kI2cLockTimeout) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    esp_err_t err =
        expander_.Init(address, sclSpeedHz);

    if (err == ESP_OK) {
        err = scanner_.Init();
    }

    xSemaphoreGive(i2cMutex_);

    if (err == ESP_OK) {
        ESP_LOGI(TAG, "MATRIX READY");
        ESP_LOGI(
            TAG,
            "VOLUME ENCODER READY: GPA5/GPA6/GPA7");
        ESP_LOGI(
            TAG,
            "PITCH ENCODER READY: GPB4/GPB5/GPB6");
    }

    return err;
}

bool InputController::Start()
{
    return xTaskCreate(
        TaskEntry,
        "MatrixTask",
        6144,
        this,
        4,
        &taskHandle_) == pdPASS;
}

TaskHandle_t InputController::GetTaskHandle() const
{
    return taskHandle_;
}

void InputController::TaskEntry(void* argument)
{
    static_cast<InputController*>(argument)->Run();
    vTaskDelete(nullptr);
}

void InputController::Run()
{
    const bool watchdogRegistered =
        TaskWatchdog::RegisterCurrent(
            errors_,
            SystemMonitor::InputTask);

    while (true) {
        if (watchdogRegistered) {
            TaskWatchdog::Reset();
        }

        InputScanResult result{};

        if (xSemaphoreTake(
                i2cMutex_,
                kI2cLockTimeout) != pdTRUE) {
            HandleScanError(
                ErrorCode::I2cLockTimeout,
                ESP_ERR_TIMEOUT);
            DelayWithWatchdog(
                retryDelayMs_,
                watchdogRegistered);
            continue;
        }

        const esp_err_t err = scanner_.Scan(result);
        xSemaphoreGive(i2cMutex_);

        if (err != ESP_OK) {
            HandleScanError(
                ErrorCode::InputScanFailed,
                err);

            if (consecutiveErrors_ >=
                kReinitializeThreshold) {
                TryReinitialize();
            }

            DelayWithWatchdog(
                retryDelayMs_,
                watchdogRegistered);
            continue;
        }

        if (consecutiveErrors_ != 0) {
            ESP_LOGI(TAG, "Input controller recovered");
            ClearInputErrors();
        }

        const TickType_t now = xTaskGetTickCount();
        const uint32_t nowMs = static_cast<uint32_t>(
            now * portTICK_PERIOD_MS);

        ProcessEncoders(result, nowMs);
        ProcessMatrix(result.matrixButtons, now);

        vTaskDelay(pdMS_TO_TICKS(2));
    }
}

bool InputController::SendCommand(
    AudioCommandType type,
    uint8_t padId)
{
    const AudioCommand command{type, padId};

    if (type == AudioCommandType::Stop) {
        xQueueReset(commandQueue_);

        if (xQueueSendToFront(
                commandQueue_, &command, 0) == pdTRUE) {
            errors_.Clear(
                ErrorCode::CommandQueueFull);
            return true;
        }

        AudioCommand discarded{};
        xQueueReceive(commandQueue_, &discarded, 0);

        if (xQueueSendToFront(
                commandQueue_, &command, 0) == pdTRUE) {
            ESP_LOGW(
                TAG,
                "Audio queue full: older command dropped");
            errors_.Clear(
                ErrorCode::CommandQueueFull);
            return true;
        }
    } else if (xQueueSend(
                   commandQueue_,
                   &command,
                   0) == pdTRUE) {
        errors_.Clear(ErrorCode::CommandQueueFull);
        return true;
    }

    errors_.Report(
        ErrorCode::CommandQueueFull,
        ErrorDomain::FreeRtos,
        ErrorSeverity::Warning,
        0,
        static_cast<uint32_t>(type),
        xTaskGetTickCount());
    ESP_LOGW(TAG, "Audio command queue full");
    return false;
}

void InputController::HandleScanError(
    ErrorCode code,
    esp_err_t cause)
{
    ++consecutiveErrors_;

    errors_.Report(
        code,
        code == ErrorCode::I2cLockTimeout
            ? ErrorDomain::I2c
            : ErrorDomain::Input,
        ErrorSeverity::Recoverable,
        cause,
        address_,
        xTaskGetTickCount());

    if (systemStatus_.GetState() !=
            SystemState::Fatal &&
        systemStatus_.GetState() !=
            SystemState::Recovering) {
        systemStatus_.SetState(
            SystemState::Degraded);
    }

    if (consecutiveErrors_ == 1 ||
        consecutiveErrors_ == 3 ||
        consecutiveErrors_ % 25 == 0) {
        ESP_LOGE(
            TAG,
            "Input scan failure #%lu: %s",
            static_cast<unsigned long>(
                consecutiveErrors_),
            esp_err_to_name(cause));
    }

    if (consecutiveErrors_ >=
        kReinitializeThreshold) {
        retryDelayMs_ =
            retryDelayMs_ >= 2500
                ? 5000
                : retryDelayMs_ * 2;
    }
}

bool InputController::TryReinitialize()
{
    if (xSemaphoreTake(
            i2cMutex_,
            kI2cLockTimeout) != pdTRUE) {
        return false;
    }

    const esp_err_t err = scanner_.Init();
    xSemaphoreGive(i2cMutex_);

    if (err != ESP_OK) {
        return false;
    }

    ResetInputState();
    ClearInputErrors();
    ESP_LOGI(TAG, "MCP23017 input reinitialized");
    return true;
}

void InputController::ClearInputErrors()
{
    errors_.Clear(
        ErrorCode::InputScanFailed,
        address_);
    errors_.Clear(
        ErrorCode::I2cLockTimeout,
        address_);
    consecutiveErrors_ = 0;
    retryDelayMs_ = 200;
    RefreshSystemState();
}

void InputController::ResetInputState()
{
    volumeEncoder_ = RotaryEncoder{};
    pitchEncoder_ = RotaryEncoder{};

    for (size_t i = 0;
         i < BoardConfig::Input::Matrix::kButtonCount;
         ++i) {
        pressedLatched_[i] = false;
        releasePending_[i] = false;
        releaseStarted_[i] = 0;
    }
}

void InputController::RefreshSystemState()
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

void InputController::ProcessEncoders(
    const InputScanResult& result,
    uint32_t nowMs)
{
    const uint8_t volumePins =
        result.volumeEncoderPins;
    const uint8_t pitchPins =
        result.pitchEncoderPins;

    const RotaryEncoderUpdate volumeUpdate =
        volumeEncoder_.Update(
            (volumePins &
                BoardConfig::Input::VolumeEncoder::
                    kClkMask) != 0,
            (volumePins &
                BoardConfig::Input::VolumeEncoder::
                    kDtMask) != 0,
            (volumePins &
                BoardConfig::Input::VolumeEncoder::
                    kSwitchMask) == 0,
            nowMs);
    const RotaryEncoderUpdate pitchUpdate =
        pitchEncoder_.Update(
            (pitchPins &
                BoardConfig::Input::PitchEncoder::
                    kClkMask) != 0,
            (pitchPins &
                BoardConfig::Input::PitchEncoder::
                    kDtMask) != 0,
            (pitchPins &
                BoardConfig::Input::PitchEncoder::
                    kSwitchMask) == 0,
            nowMs);

    if (volumeUpdate.steps > 0) {
        ESP_LOGI(TAG, "ENCODER: clockwise");
        SendCommand(AudioCommandType::VolumeUp);
    } else if (volumeUpdate.steps < 0) {
        ESP_LOGI(TAG, "ENCODER: counterclockwise");
        SendCommand(AudioCommandType::VolumeDown);
    }

    if (volumeUpdate.buttonPressed) {
        ESP_LOGI(TAG, "ENCODER: button pressed");
        SendCommand(AudioCommandType::ToggleMute);
    }

    if (pitchUpdate.steps > 0) {
        ESP_LOGI(TAG, "PITCH ENCODER: clockwise");
        SendCommand(AudioCommandType::PitchUp);
    } else if (pitchUpdate.steps < 0) {
        ESP_LOGI(
            TAG,
            "PITCH ENCODER: counterclockwise");
        SendCommand(AudioCommandType::PitchDown);
    }

    if (pitchUpdate.buttonPressed) {
        ESP_LOGI(TAG, "PITCH ENCODER: button pressed");
        SendCommand(AudioCommandType::ResetPitch);
    }
}

void InputController::ProcessMatrix(
    uint16_t pressed,
    TickType_t now)
{
    const TickType_t releaseDebounce =
        pdMS_TO_TICKS(15);

    for (uint8_t i = 0;
         i < BoardConfig::Input::Matrix::kButtonCount;
         ++i) {
        const bool current =
            (pressed & (1U << i)) != 0;

        if (!current) {
            if (!pressedLatched_[i]) {
                continue;
            }

            if (!releasePending_[i]) {
                releasePending_[i] = true;
                releaseStarted_[i] = now;
            } else if (
                now - releaseStarted_[i] >=
                    releaseDebounce) {
                pressedLatched_[i] = false;
                releasePending_[i] = false;
            }

            continue;
        }

        releasePending_[i] = false;

        if (pressedLatched_[i]) {
            continue;
        }

        pressedLatched_[i] = true;
        ESP_LOGI(
            TAG,
            "S%u PRESSED",
            static_cast<unsigned>(i + 1U));

        if (i < 5) {
            SendCommand(
                AudioCommandType::SelectSample,
                static_cast<uint8_t>(i + 1));
        } else if (i == 5) {
            SendCommand(AudioCommandType::PlayPause);
        } else if (i == 6) {
            SendCommand(AudioCommandType::Stop);
        } else if (i == 7) {
            SendCommand(AudioCommandType::Restart);
        }
    }
}
