#include "diagnostics/SystemMonitor.hpp"

#include "diagnostics/HealthPolicy.hpp"
#include "diagnostics/TaskWatchdog.hpp"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"

namespace {

const char* TAG = "SystemMonitor";
constexpr uint32_t kCheckIntervalMs = 10000;
constexpr uint32_t kInternalHeapCaps =
    MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;

bool IsUnexpectedReset(esp_reset_reason_t reason)
{
    return reason == ESP_RST_PANIC ||
           reason == ESP_RST_INT_WDT ||
           reason == ESP_RST_TASK_WDT ||
           reason == ESP_RST_WDT ||
           reason == ESP_RST_BROWNOUT ||
           reason == ESP_RST_PWR_GLITCH ||
           reason == ESP_RST_CPU_LOCKUP;
}

}

SystemMonitor::SystemMonitor(
    ErrorStorage& errors,
    SystemStatus& systemStatus)
    : errors_(errors),
      systemStatus_(systemStatus)
{
}

bool SystemMonitor::Start(
    TaskHandle_t audioTask,
    TaskHandle_t inputTask,
    TaskHandle_t displayTask,
    TaskHandle_t settingsTask)
{
    tasks_ = {{
        {audioTask, AudioTask, "AudioTask"},
        {inputTask, InputTask, "MatrixTask"},
        {displayTask, DisplayTask, "DisplayTask"},
        {settingsTask, SettingsTask, "SettingsTask"}
    }};

    return xTaskCreate(
        TaskEntry,
        "HealthTask",
        4096,
        this,
        1,
        &taskHandle_) == pdPASS;
}

void SystemMonitor::ReportResetReason(
    ErrorStorage& errors)
{
    const esp_reset_reason_t reason =
        esp_reset_reason();

    ESP_LOGI(
        TAG,
        "Previous reset reason: %d",
        static_cast<int>(reason));

    if (!IsUnexpectedReset(reason)) {
        return;
    }

    errors.Report(
        ErrorCode::UnexpectedReset,
        ErrorDomain::Application,
        ErrorSeverity::Warning,
        static_cast<int32_t>(reason),
        0,
        xTaskGetTickCount());
}

void SystemMonitor::TaskEntry(void* argument)
{
    static_cast<SystemMonitor*>(argument)->Run();
    vTaskDelete(nullptr);
}

void SystemMonitor::Run()
{
    const bool watchdogRegistered =
        TaskWatchdog::RegisterCurrent(
            errors_,
            MonitorTask);

    while (true) {
        CheckHealth();

        if (watchdogRegistered) {
            TaskWatchdog::Reset();
        }

        vTaskDelay(pdMS_TO_TICKS(1000));

        for (uint32_t elapsed = 1000;
             elapsed < kCheckIntervalMs;
             elapsed += 1000) {
            if (watchdogRegistered) {
                TaskWatchdog::Reset();
            }

            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }
}

void SystemMonitor::CheckHealth()
{
    const size_t freeHeap =
        heap_caps_get_free_size(kInternalHeapCaps);
    const size_t minimumHeap =
        heap_caps_get_minimum_free_size(
            kInternalHeapCaps);
    const HealthAssessment heapAssessment =
        HealthPolicy::Evaluate(
            {freeHeap, minimumHeap,
             HealthPolicy::kLowStackBytes});

    if (heapAssessment.lowHeap) {
        errors_.Report(
            ErrorCode::LowHeap,
            ErrorDomain::FreeRtos,
            heapAssessment.criticalHeap
                ? ErrorSeverity::Recoverable
                : ErrorSeverity::Warning,
            static_cast<int32_t>(freeHeap),
            0,
            xTaskGetTickCount());
    } else {
        errors_.Clear(ErrorCode::LowHeap);
    }

    for (const WatchedTask& task : tasks_) {
        CheckTask(task);
    }

    CheckTask(
        {taskHandle_, MonitorTask, "HealthTask"});
    RefreshSystemState();

    ESP_LOGI(
        TAG,
        "heap=%u min=%u",
        static_cast<unsigned>(freeHeap),
        static_cast<unsigned>(minimumHeap));
}

void SystemMonitor::CheckTask(
    const WatchedTask& task)
{
    if (!task.handle) {
        return;
    }

    const uint32_t stackFree =
        static_cast<uint32_t>(
            uxTaskGetStackHighWaterMark(task.handle));
    const HealthAssessment assessment =
        HealthPolicy::Evaluate(
            {
                HealthPolicy::kLowHeapBytes,
                HealthPolicy::kLowHeapBytes,
                stackFree
            });

    if (assessment.lowStack) {
        errors_.Report(
            ErrorCode::LowTaskStack,
            ErrorDomain::FreeRtos,
            assessment.criticalStack
                ? ErrorSeverity::Recoverable
                : ErrorSeverity::Warning,
            static_cast<int32_t>(stackFree),
            task.context,
            xTaskGetTickCount());
        ESP_LOGW(
            TAG,
            "%s stack floor: %lu bytes",
            task.name,
            static_cast<unsigned long>(stackFree));
    } else {
        errors_.Clear(
            ErrorCode::LowTaskStack,
            task.context);
    }
}

void SystemMonitor::RefreshSystemState()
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
