#pragma once

#include <cstdint>

#include "audio/AudioCommand.hpp"
#include "BoardConfig.hpp"
#include "input/InputScanner.hpp"
#include "drivers/MCP23017.hpp"
#include "input/RotaryEncoder.hpp"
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
        QueueHandle_t commandQueue);

    esp_err_t Init(
        uint8_t address,
        uint32_t sclSpeedHz);
    bool Start();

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

    MCP23017 expander_;
    InputScanner scanner_;
    SemaphoreHandle_t i2cMutex_;
    QueueHandle_t commandQueue_;

    RotaryEncoder volumeEncoder_;
    RotaryEncoder pitchEncoder_;
    bool pressedLatched_[
        BoardConfig::Input::Matrix::kButtonCount] = {};
    bool releasePending_[
        BoardConfig::Input::Matrix::kButtonCount] = {};
    TickType_t releaseStarted_[
        BoardConfig::Input::Matrix::kButtonCount] = {};
};
