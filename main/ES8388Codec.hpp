
#pragma once

#include <cstdint>

#include "esp_err.h"
#include "driver/i2c_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

class ES8388Codec {
public:
    ES8388Codec(
        i2c_master_bus_handle_t bus,
        SemaphoreHandle_t i2cMutex);

    esp_err_t Init();
    esp_err_t SetMute(bool mute);

private:
    esp_err_t WriteRegister(
        uint8_t reg,
        uint8_t value
    );

    i2c_master_bus_handle_t bus_;
    i2c_master_dev_handle_t device_ = nullptr;
    SemaphoreHandle_t i2cMutex_ = nullptr;
};
