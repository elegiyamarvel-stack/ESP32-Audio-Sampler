#pragma once

#include <cstdint>

#include "driver/i2c_master.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

class SamplerApplication {
public:
    bool Start();

private:
    static void AudioTaskEntry(void* argument);

    bool CreateQueues();
    bool InitializeI2c();
    esp_err_t ProbeI2cAddress(uint8_t address) const;
    uint8_t DetectOledAddress() const;
    void Run();

    QueueHandle_t commandQueue_ = nullptr;
    QueueHandle_t displayQueue_ = nullptr;
    SemaphoreHandle_t i2cMutex_ = nullptr;
    i2c_master_bus_handle_t i2cBus_ = nullptr;
    bool started_ = false;
};
