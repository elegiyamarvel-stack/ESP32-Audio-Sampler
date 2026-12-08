#include "diagnostics/TaskWatchdog.hpp"

#include "diagnostics/ErrorStorage.hpp"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "freertos/task.h"

namespace {

const char* TAG = "TaskWatchdog";

}

bool TaskWatchdog::RegisterCurrent(
    ErrorStorage& errors,
    uint32_t context)
{
    const esp_err_t err = esp_task_wdt_add(nullptr);

    if (err == ESP_OK) {
        errors.Clear(
            ErrorCode::TaskWatchdogFailed,
            context);
        return true;
    }

    errors.Report(
        ErrorCode::TaskWatchdogFailed,
        ErrorDomain::FreeRtos,
        ErrorSeverity::Recoverable,
        err,
        context,
        xTaskGetTickCount());
    ESP_LOGE(
        TAG,
        "Cannot register task %lu: %s",
        static_cast<unsigned long>(context),
        esp_err_to_name(err));
    return false;
}

void TaskWatchdog::Reset()
{
    esp_task_wdt_reset();
}

void TaskWatchdog::UnregisterCurrent()
{
    esp_task_wdt_delete(nullptr);
}
