#pragma once

#include <cstdint>

#include "BoardConfig.hpp"
#include "input/InputScanner.hpp"
#include "drivers/MCP23017.hpp"
#include "diagnostics/ErrorStorage.hpp"
#include "diagnostics/SystemStatus.hpp"
#include "input/RotaryEncoder.hpp"
#include "model/AudioCommand.hpp"
#include "driver/i2c_master.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

class InputController {
public:
    InputController(
        i2c_master_bus_handle_t bus,
        SemaphoreHandle_t i2cMutex,
        ErrorStorage& errors,
        SystemStatus& systemStatus,
        QueueHandle_t commandQueue);

    esp_err_t Init(
        uint8_t address,
        uint32_t sclSpeedHz);
    bool Start();
    TaskHandle_t GetTaskHandle() const;

private:
    static void TaskEntry(void* argument);
    void Run();

    bool SendCommand(
        AudioCommandType type,
        uint8_t padId = 0);
    void ProcessEncoders(
        const InputScanResult& result,
        uint32_t nowMs);
    void ProcessMatrix(
        uint16_t pressed,
        TickType_t now);
    void HandleScanError(
        ErrorCode code,
        esp_err_t cause);
    bool TryReinitialize();
    void ClearInputErrors();
    void ResetInputState();
    void RefreshSystemState();

    MCP23017 expander_;
    InputScanner scanner_;
    SemaphoreHandle_t i2cMutex_;
    ErrorStorage& errors_;
    SystemStatus& systemStatus_;
    QueueHandle_t commandQueue_;
    uint8_t address_ = 0;
    uint32_t consecutiveErrors_ = 0;
    uint32_t retryDelayMs_ = 200;
    TaskHandle_t taskHandle_ = nullptr;

    RotaryEncoder volumeEncoder_;
    RotaryEncoder pitchEncoder_;
    bool pressedLatched_[
        BoardConfig::Input::Matrix::kButtonCount] = {};
    bool releasePending_[
        BoardConfig::Input::Matrix::kButtonCount] = {};
    TickType_t releaseStarted_[
        BoardConfig::Input::Matrix::kButtonCount] = {};
};
