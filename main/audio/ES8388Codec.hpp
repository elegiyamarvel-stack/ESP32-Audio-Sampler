
#pragma once

#include <cstdint>

#include "esp_err.h"
#include "driver/i2c_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

class ES8388Codec {
public:
    // Safe first-boot value. Persistent settings override it
    // after NVS is initialized.
    static constexpr uint8_t kDefaultVolumePercent = 50;

    ES8388Codec(
        i2c_master_bus_handle_t bus,
        SemaphoreHandle_t i2cMutex,
        uint8_t address,
        uint32_t sclSpeedHz);

    esp_err_t Init();
    esp_err_t SetVolume(uint8_t percent);
    esp_err_t SetMuted(bool muted);
    esp_err_t SetPlaybackActive(bool active);

    uint8_t GetVolume() const;

private:
    static uint8_t VolumeToRegister(uint8_t percent);
    esp_err_t ApplyMute();
    esp_err_t WriteRegister(
        uint8_t reg,
        uint8_t value
    );

    i2c_master_bus_handle_t bus_;
    i2c_master_dev_handle_t device_ = nullptr;
    SemaphoreHandle_t i2cMutex_ = nullptr;
    uint8_t address_;
    uint32_t sclSpeedHz_;

    uint8_t volumePercent_ = kDefaultVolumePercent;
    bool muted_ = false;
    bool playbackActive_ = false;
};
