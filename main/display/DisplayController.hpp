#pragma once

#include <cstdint>

#include "diagnostics/ErrorStorage.hpp"
#include "diagnostics/SystemStatus.hpp"
#include "drivers/DisplayManager.hpp"
#include "model/DisplayState.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

class DisplayController {
public:
    DisplayController(
        DisplayManager& display,
        QueueHandle_t stateQueue,
        ErrorStorage& errors,
        SystemStatus& systemStatus,
        uint8_t primaryAddress,
        uint8_t secondaryAddress,
        uint32_t sclSpeedHz);

    bool Start();
    void Publish(const DisplayState& state);
    TaskHandle_t GetTaskHandle() const;

private:
    static void TaskEntry(void* argument);
    void Run();
    esp_err_t Render(const DisplayState& state);
    esp_err_t TryInitialize();
    void ReportError(
        ErrorCode code,
        esp_err_t cause);
    void ClearErrors();
    void RefreshSystemState();

    DisplayManager& display_;
    QueueHandle_t stateQueue_;
    ErrorStorage& errors_;
    SystemStatus& systemStatus_;
    uint8_t primaryAddress_;
    uint8_t secondaryAddress_;
    uint32_t sclSpeedHz_;
    TickType_t nextRecovery_ = 0;
    TickType_t lastRender_ = 0;
    DisplayState lastState_{};
    bool haveState_ = false;
    bool dirty_ = false;
    TaskHandle_t taskHandle_ = nullptr;
};
