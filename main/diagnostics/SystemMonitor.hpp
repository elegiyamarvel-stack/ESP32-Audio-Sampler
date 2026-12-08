#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "diagnostics/ErrorStorage.hpp"
#include "diagnostics/SystemStatus.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

class SystemMonitor {
public:
    enum TaskContext : uint32_t {
        AudioTask = 1,
        InputTask = 2,
        DisplayTask = 3,
        MonitorTask = 4,
        SettingsTask = 5
    };

    SystemMonitor(
        ErrorStorage& errors,
        SystemStatus& systemStatus);

    bool Start(
        TaskHandle_t audioTask,
        TaskHandle_t inputTask,
        TaskHandle_t displayTask,
        TaskHandle_t settingsTask);

    static void ReportResetReason(
        ErrorStorage& errors);

private:
    struct WatchedTask {
        TaskHandle_t handle = nullptr;
        uint32_t context = 0;
        const char* name = nullptr;
    };

    static void TaskEntry(void* argument);
    void Run();
    void CheckHealth();
    void CheckTask(const WatchedTask& task);
    void RefreshSystemState();

    ErrorStorage& errors_;
    SystemStatus& systemStatus_;
    std::array<WatchedTask, 4> tasks_{};
    TaskHandle_t taskHandle_ = nullptr;
};
