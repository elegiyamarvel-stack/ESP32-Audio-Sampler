
#pragma once

#include <array>
#include <cstdint>

#include "esp_err.h"
#include "driver/i2c_master.h"

class DisplayManager {
public:
    explicit DisplayManager(i2c_master_bus_handle_t bus);

    esp_err_t Init(uint8_t address = 0x3C);

    esp_err_t Show(
        const char* line1,
        const char* line2,
        const char* line3,
        const char* line4
    );

    bool IsReady() const;

private:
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

    std::array<uint8_t, 1024> framebuffer_{};
    bool ready_ = false;
};
