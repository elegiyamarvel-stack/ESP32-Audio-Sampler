

#include "ES8388Codec.hpp"

#include <cstdint>

#include "esp_log.h"

static const char* TAG = "ES8388";

ES8388Codec::ES8388Codec(
    i2c_master_bus_handle_t bus,
    SemaphoreHandle_t i2cMutex)
    : bus_(bus),
      i2cMutex_(i2cMutex)
{
}

esp_err_t ES8388Codec::WriteRegister(
    uint8_t reg, uint8_t value)
{
    if (!device_ || !i2cMutex_) {
        return ESP_ERR_INVALID_STATE;
    }

    const uint8_t data[] = {reg, value};

    if (xSemaphoreTake(
            i2cMutex_, portMAX_DELAY) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    const esp_err_t err = i2c_master_transmit(
        device_, data, sizeof(data), 100);

    xSemaphoreGive(i2cMutex_);
    return err;
}

esp_err_t ES8388Codec::SetMute(bool mute)
{
    return WriteRegister(0x19, mute ? 0x04 : 0x00);
}

esp_err_t ES8388Codec::Init()
{
    if (!bus_ || device_) {
        return ESP_ERR_INVALID_STATE;
    }

    i2c_device_config_t config = {};
    config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    config.device_address = 0x10;
    config.scl_speed_hz = 100000;

    esp_err_t err = i2c_master_bus_add_device(
        bus_, &config, &device_);

    if (err != ESP_OK) {
        return err;
    }

    struct RegisterValue {
        uint8_t reg;
        uint8_t value;
    };

    // Basic 16-bit stereo DAC configuration.
    const RegisterValue setup[] = {
        {0x19, 0x04}, // Mute DAC initially
        {0x01, 0x50}, // Control 2
        {0x02, 0x00}, // Chip power
        {0x35, 0xA0},
        {0x37, 0xD0},
        {0x39, 0xD0},
        {0x08, 0x00}, // Codec is I2S slave
        {0x04, 0xC0}, // DAC off while configuring
        {0x00, 0x12}, // Control 1
        {0x17, 0x18}, // 16-bit I2S
        {0x18, 0x02}, // MCLK / LRCK = 256
        {0x26, 0x00}, // Left/right DAC mixer
        {0x27, 0x90}, // Left DAC routing
        {0x2A, 0x90}, // Right DAC routing
        {0x2B, 0x80}, // Clock routing
        {0x2D, 0x00},
        {0x1A, 0x00}, // Left DAC digital volume: 0 dB
        {0x1B, 0x00}, // Right DAC digital volume: 0 dB
        {0x2E, 0x1E}, // LOUT1 volume: 0 dB
        {0x2F, 0x1E}, // ROUT1 volume: 0 dB
        {0x30, 0x1E}, // LOUT2 volume: 0 dB
        {0x31, 0x1E}, // ROUT2 volume: 0 dB
        {0x03, 0xFF}, // ADC disabled
        {0x04, 0x3C}  // DAC and outputs enabled
    };

    for (const auto& entry : setup) {
        err = WriteRegister(entry.reg, entry.value);

        if (err != ESP_OK) {
            ESP_LOGE(TAG,
                     "Register 0x%02X failed: %s",
                     entry.reg,
                     esp_err_to_name(err));

            i2c_master_bus_rm_device(device_);
            device_ = nullptr;
            return err;
        }
    }

    ESP_LOGI(TAG, "ES8388 configured");

    return ESP_OK;
}
