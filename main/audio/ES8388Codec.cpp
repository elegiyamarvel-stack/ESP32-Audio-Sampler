

#include "audio/ES8388Codec.hpp"

#include <cstdint>

#include "esp_log.h"

static const char* TAG = "ES8388";

namespace {
constexpr TickType_t kI2cLockTimeout =
    pdMS_TO_TICKS(100);
constexpr uint8_t LOUT1_VOLUME = 0x2E;
constexpr uint8_t ROUT1_VOLUME = 0x2F;
constexpr uint8_t LOUT2_VOLUME = 0x30;
constexpr uint8_t ROUT2_VOLUME = 0x31;
constexpr uint8_t DAC_CONTROL3 = 0x19;
constexpr uint8_t kOutputVolumeRange = 0x1E;
}

ES8388Codec::ES8388Codec(
    i2c_master_bus_handle_t bus,
    SemaphoreHandle_t i2cMutex,
    uint8_t address,
    uint32_t sclSpeedHz)
    : bus_(bus),
      i2cMutex_(i2cMutex),
      address_(address),
      sclSpeedHz_(sclSpeedHz)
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
            i2cMutex_,
            kI2cLockTimeout) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    const esp_err_t err = i2c_master_transmit(
        device_, data, sizeof(data), 100);

    xSemaphoreGive(i2cMutex_);
    return err;
}

uint8_t ES8388Codec::VolumeToRegister(uint8_t percent)
{
    const uint8_t limited =
        percent > 100 ? 100 : percent;

    // The active LyraT speaker path behaves as attenuation:
    // lower register values are louder, higher values quieter.
    // Zero percent is additionally guaranteed by DAC mute and
    // PCM silencing.
    return static_cast<uint8_t>(
        (static_cast<uint16_t>(100U - limited) *
         kOutputVolumeRange + 50U) / 100U);
}

esp_err_t ES8388Codec::ApplyMute()
{
    const bool effectiveMute =
        muted_ || !playbackActive_ ||
        volumePercent_ == 0;

    return WriteRegister(
        DAC_CONTROL3,
        effectiveMute ? 0x04 : 0x00);
}

esp_err_t ES8388Codec::SetVolume(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }

    const esp_err_t err = WriteRegister(
        LOUT1_VOLUME,
        VolumeToRegister(percent));

    if (err != ESP_OK) {
        return err;
    }

    // On ESP32-LyraT V4.3 the left NS4150 input is fed by
    // DAC_LOUT1. Other outputs remain unchanged at runtime.
    volumePercent_ = percent;
    return ApplyMute();
}

esp_err_t ES8388Codec::SetMuted(bool muted)
{
    const bool previous = muted_;
    muted_ = muted;

    const esp_err_t err = ApplyMute();

    if (err != ESP_OK) {
        muted_ = previous;
    }

    return err;
}

esp_err_t ES8388Codec::SetPlaybackActive(bool active)
{
    const bool previous = playbackActive_;
    playbackActive_ = active;

    const esp_err_t err = ApplyMute();

    if (err != ESP_OK) {
        playbackActive_ = previous;
    }

    return err;
}

uint8_t ES8388Codec::GetVolume() const
{
    return volumePercent_;
}

esp_err_t ES8388Codec::Init()
{
    if (!bus_ || device_) {
        return ESP_ERR_INVALID_STATE;
    }

    i2c_device_config_t config = {};
    config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    config.device_address = address_;
    config.scl_speed_hz = sclSpeedHz_;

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
        {DAC_CONTROL3, 0x04}, // Mute DAC initially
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
        {LOUT1_VOLUME,
         VolumeToRegister(volumePercent_)},
        {ROUT1_VOLUME,
         VolumeToRegister(volumePercent_)},
        {LOUT2_VOLUME, 0x1E}, // LOUT2 volume: 0 dB
        {ROUT2_VOLUME, 0x1E}, // ROUT2 volume: 0 dB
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
