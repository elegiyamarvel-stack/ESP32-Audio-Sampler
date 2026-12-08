
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "esp_err.h"
#include "driver/i2c_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

class DisplayManager {
public:
    DisplayManager(
        i2c_master_bus_handle_t bus,
        SemaphoreHandle_t i2cMutex);

    esp_err_t Init(
        uint8_t address,
        uint32_t sclSpeedHz);

    esp_err_t Show(
        const char* line1,
        const char* line2,
        const char* line3,
        const char* line4,
        const char* line5 = nullptr,
        const char* line6 = nullptr
    );

    bool IsReady() const;

private:
    esp_err_t Transmit(
        const uint8_t* data,
        size_t size);
    esp_err_t SendCommand(uint8_t command);
    esp_err_t SendBuffer();

    void Clear();
    void DrawText(
        uint8_t x,
        uint8_t page,
        const char* text
    );

    i2c_master_bus_handle_t bus_;
    i2c_master_dev_handle_t device_ = nullptr;
    SemaphoreHandle_t i2cMutex_ = nullptr;

    std::array<uint8_t, 1024> framebuffer_{};
    std::array<uint8_t, 1024> sentFramebuffer_{};
    bool hasSentFramebuffer_ = false;
    bool ready_ = false;
};
