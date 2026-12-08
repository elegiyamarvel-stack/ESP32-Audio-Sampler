#include "drivers/SettingsStorage.hpp"

#include <algorithm>

#include "diagnostics/SystemMonitor.hpp"
#include "diagnostics/TaskWatchdog.hpp"
#include "esp_log.h"
#include "nvs_flash.h"

namespace {

const char* TAG = "SettingsStorage";
constexpr uint32_t kSaveDebounceMs = 1000;

}

SettingsStorage::SettingsStorage(ErrorStorage& errors)
    : errors_(errors)
{
}

SettingsStorage::~SettingsStorage()
{
    if (handle_ != 0) {
        nvs_close(handle_);
    }
}

esp_err_t SettingsStorage::Init()
{
    esp_err_t err = nvs_flash_init();

    if (err == ESP_ERR_NVS_NO_FREE_PAGES ||
        err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        err = nvs_flash_erase();

        if (err == ESP_OK) {
            err = nvs_flash_init();
        }
    }

    if (err == ESP_OK) {
        err = nvs_open(
            "sampler",
            NVS_READWRITE,
            &handle_);
    }

    if (err != ESP_OK) {
        errors_.Report(
            ErrorCode::SettingsInitFailed,
            ErrorDomain::Application,
            ErrorSeverity::Warning,
            err,
            0,
            xTaskGetTickCount());
        return err;
    }

    errors_.Clear(ErrorCode::SettingsInitFailed);
    return ESP_OK;
}

bool SettingsStorage::LoadVolume(uint8_t& percent)
{
    if (handle_ == 0) {
        return false;
    }

    uint8_t stored = 0;
    const esp_err_t err =
        nvs_get_u8(handle_, "volume", &stored);

    if (err == ESP_ERR_NVS_NOT_FOUND) {
        percent = kDefaultVolumePercent;
        return true;
    }

    if (err != ESP_OK || stored > 100) {
        errors_.Report(
            ErrorCode::SettingsReadFailed,
            ErrorDomain::Application,
            ErrorSeverity::Warning,
            err,
            0,
            xTaskGetTickCount());
        return false;
    }

    percent = stored;
    errors_.Clear(ErrorCode::SettingsReadFailed);
    return true;
}

bool SettingsStorage::Start()
{
    if (handle_ == 0) {
        return false;
    }

    queue_ = xQueueCreate(1, sizeof(uint8_t));

    if (!queue_) {
        return false;
    }

    const bool started = xTaskCreate(
        TaskEntry,
        "SettingsTask",
        3072,
        this,
        1,
        &taskHandle_) == pdPASS;

    if (!started) {
        vQueueDelete(queue_);
        queue_ = nullptr;
    }

    return started;
}

bool SettingsStorage::RequestVolumeSave(
    uint8_t percent)
{
    if (!queue_) {
        return false;
    }

    percent = std::min<uint8_t>(percent, 100);
    return xQueueOverwrite(queue_, &percent) == pdTRUE;
}

TaskHandle_t SettingsStorage::GetTaskHandle() const
{
    return taskHandle_;
}

void SettingsStorage::TaskEntry(void* argument)
{
    static_cast<SettingsStorage*>(argument)->Run();
    vTaskDelete(nullptr);
}

void SettingsStorage::Run()
{
    const bool watchdogRegistered =
        TaskWatchdog::RegisterCurrent(
            errors_,
            SystemMonitor::SettingsTask);

    while (true) {
        uint8_t pending = 0;

        if (xQueueReceive(
                queue_,
                &pending,
                pdMS_TO_TICKS(1000)) != pdTRUE) {
            if (watchdogRegistered) {
                TaskWatchdog::Reset();
            }
            continue;
        }

        while (true) {
            uint8_t newer = 0;

            if (xQueueReceive(
                    queue_,
                    &newer,
                    pdMS_TO_TICKS(kSaveDebounceMs)) !=
                pdTRUE) {
                break;
            }

            pending = newer;

            if (watchdogRegistered) {
                TaskWatchdog::Reset();
            }
        }

        SaveVolume(pending);

        if (watchdogRegistered) {
            TaskWatchdog::Reset();
        }
    }
}

void SettingsStorage::SaveVolume(uint8_t percent)
{
    esp_err_t err =
        nvs_set_u8(handle_, "volume", percent);

    if (err == ESP_OK) {
        err = nvs_commit(handle_);
    }

    if (err != ESP_OK) {
        errors_.Report(
            ErrorCode::SettingsWriteFailed,
            ErrorDomain::Application,
            ErrorSeverity::Warning,
            err,
            0,
            xTaskGetTickCount());
        ESP_LOGE(
            TAG,
            "Volume save failed: %s",
            esp_err_to_name(err));
        return;
    }

    errors_.Clear(ErrorCode::SettingsWriteFailed);
    ESP_LOGI(
        TAG,
        "Volume saved: %u%%",
        static_cast<unsigned>(percent));
}
