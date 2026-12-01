#include "input/InputController.hpp"

#include "esp_log.h"

namespace {

const char* TAG = "AudioSampler";

}

InputController::InputController(
    i2c_master_bus_handle_t bus,
    SemaphoreHandle_t i2cMutex,
    QueueHandle_t commandQueue)
    : expander_(bus),
      scanner_(expander_),
      i2cMutex_(i2cMutex),
      commandQueue_(commandQueue)
{
}

esp_err_t InputController::Init(
    uint8_t address,
    uint32_t sclSpeedHz)
{
    if (!i2cMutex_ || !commandQueue_) {
        return ESP_ERR_INVALID_STATE;
    }

    if (xSemaphoreTake(
            i2cMutex_, portMAX_DELAY) != pdTRUE) {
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
        nullptr) == pdPASS;
}

void InputController::TaskEntry(void* argument)
{
    static_cast<InputController*>(argument)->Run();
    vTaskDelete(nullptr);
}

void InputController::Run()
{
    while (true) {
        InputScanResult result{};

        if (xSemaphoreTake(
                i2cMutex_, portMAX_DELAY) != pdTRUE) {
            ESP_LOGE(TAG, "Cannot lock I2C for matrix scan");
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }

        const esp_err_t err = scanner_.Scan(result);
        xSemaphoreGive(i2cMutex_);

        if (err != ESP_OK) {
            ESP_LOGE(
                TAG,
                "Matrix scan error: %s",
                esp_err_to_name(err));
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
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
            return true;
        }

        AudioCommand discarded{};
        xQueueReceive(commandQueue_, &discarded, 0);

        if (xQueueSendToFront(
                commandQueue_, &command, 0) == pdTRUE) {
            ESP_LOGW(
                TAG,
                "Audio queue full: older command dropped");
            return true;
        }
    } else if (xQueueSend(
                   commandQueue_,
                   &command,
                   0) == pdTRUE) {
        return true;
    }

    ESP_LOGW(TAG, "Audio command queue full");
    return false;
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
