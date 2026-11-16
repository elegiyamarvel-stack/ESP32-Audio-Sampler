
#include "Esp32I2SAudioOutput.hpp"

#include <cstdint>

#include "esp_log.h"

static const char* TAG = "I2SAudio";

Esp32I2SAudioOutput::Esp32I2SAudioOutput(
    ES8388Codec& codec)
    : codec_(codec)
{
}

esp_err_t Esp32I2SAudioOutput::Init()
{
    if (tx_) {
        return ESP_ERR_INVALID_STATE;
    }

    i2s_chan_config_t channelConfig =
        I2S_CHANNEL_DEFAULT_CONFIG(
            I2S_NUM_0, I2S_ROLE_MASTER);

    esp_err_t err = i2s_new_channel(
        &channelConfig, &tx_, nullptr);

    if (err != ESP_OK) {
        return err;
    }

    i2s_std_config_t config = {
        .clk_cfg =
            I2S_STD_CLK_DEFAULT_CONFIG(44100),

        .slot_cfg =
            I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
                I2S_DATA_BIT_WIDTH_16BIT,
                I2S_SLOT_MODE_STEREO),

        .gpio_cfg = {
            .mclk = GPIO_NUM_0,
            .bclk = GPIO_NUM_5,
            .ws = GPIO_NUM_25,
            .dout = GPIO_NUM_26,
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false
            }
        }
    };

    err = i2s_channel_init_std_mode(tx_, &config);

    if (err != ESP_OK) {
        i2s_del_channel(tx_);
        tx_ = nullptr;
        return err;
    }

    ESP_LOGI(TAG, "I2S TX initialized");

    return ESP_OK;
}

bool Esp32I2SAudioOutput::Configure(
    const WavInfo& info)
{
    if (!tx_) {
        return false;
    }

    // First version: stereo PCM 16-bit only.
    if (info.channels != 2 ||
        info.bitsPerSample != 16) {
        ESP_LOGE(TAG, "Unsupported PCM channel format");
        return false;
    }

    if (info.sampleRate != 44100 &&
        info.sampleRate != 48000) {
        ESP_LOGE(TAG, "Unsupported sample rate");
        return false;
    }

    if (enabled_) {
        codec_.SetMute(true);

        if (i2s_channel_disable(tx_) != ESP_OK) {
            return false;
        }

        enabled_ = false;
    }

    if (sampleRate_ != info.sampleRate) {
        i2s_std_clk_config_t clockConfig =
            I2S_STD_CLK_DEFAULT_CONFIG(
                info.sampleRate);

        esp_err_t err =
            i2s_channel_reconfig_std_clock(
                tx_, &clockConfig);

        if (err != ESP_OK) {
            ESP_LOGE(TAG, "I2S clock change failed");
            return false;
        }

        sampleRate_ = info.sampleRate;
    }

    if (i2s_channel_enable(tx_) != ESP_OK) {
        return false;
    }

    enabled_ = true;

    if (codec_.SetMute(false) != ESP_OK) {
        i2s_channel_disable(tx_);
        enabled_ = false;
        return false;
    }

    ESP_LOGI(TAG, "Audio: %lu Hz, stereo, 16 bit",
             static_cast<unsigned long>(sampleRate_));

    return true;
}

bool Esp32I2SAudioOutput::Write(
    const uint8_t* data, size_t size)
{
    if (!enabled_ || !data || size == 0) {
        return false;
    }

    size_t offset = 0;

    while (offset < size) {
        size_t written = 0;

        esp_err_t err = i2s_channel_write(
            tx_,
            data + offset,
            size - offset,
            &written,
            100
        );

        if (err != ESP_OK || written == 0) {
            ESP_LOGE(TAG, "I2S write failed");
            return false;
        }

        offset += written;
    }

    return true;
}

void Esp32I2SAudioOutput::Stop()
{
    if (!enabled_) {
        return;
    }

    codec_.SetMute(true);
    i2s_channel_disable(tx_);
    enabled_ = false;
}
