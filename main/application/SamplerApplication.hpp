#pragma once

#include <cstdint>

#include "driver/i2c_master.h"
#include "diagnostics/ErrorStorage.hpp"
#include "diagnostics/SystemStatus.hpp"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

class SamplerApplication {
public:
    bool Start();

private:
    static void AudioTaskEntry(void* argument);

    bool CreateQueues();
    bool InitializeI2c();
    esp_err_t ProbeI2cAddress(uint8_t address) const;
    uint8_t DetectOledAddress();
    void ReportSystemError(
        ErrorCode code,
        ErrorDomain domain,
        ErrorSeverity severity,
        int32_t nativeCode = 0,
        uint32_t context = 0);
    void Run();

    QueueHandle_t commandQueue_ = nullptr;
    QueueHandle_t displayQueue_ = nullptr;
    SemaphoreHandle_t i2cMutex_ = nullptr;
    i2c_master_bus_handle_t i2cBus_ = nullptr;
    TaskHandle_t audioTaskHandle_ = nullptr;
    ErrorStorage errors_;
    SystemStatus systemStatus_;
    bool started_ = false;
};
