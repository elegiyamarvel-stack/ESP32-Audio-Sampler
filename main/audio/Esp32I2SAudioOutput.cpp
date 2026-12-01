#include "audio/Esp32I2SAudioOutput.hpp"

#include <cstdint>
#include "BoardConfig.hpp"
#include "driver/gpio.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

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

    esp_err_t err = gpio_reset_pin(
        BoardConfig::I2s::kAmplifierEnable);

    if (err != ESP_OK) {
        return err;
    }

    err = gpio_set_direction(
        BoardConfig::I2s::kAmplifierEnable,
        GPIO_MODE_OUTPUT);

    if (err != ESP_OK) {
        return err;
    }

    err = gpio_set_level(
        BoardConfig::I2s::kAmplifierEnable,
        0);

    if (err != ESP_OK) {
        return err;
    }

    i2s_chan_config_t channelConfig =
        I2S_CHANNEL_DEFAULT_CONFIG(
            BoardConfig::I2s::kPort,
            I2S_ROLE_MASTER);

    err = i2s_new_channel(
        &channelConfig, &tx_, nullptr);

    if (err != ESP_OK) {
        return err;
    }

    i2s_std_config_t config = {
        .clk_cfg =
            I2S_STD_CLK_DEFAULT_CONFIG(
                BoardConfig::I2s::kInitialSampleRate),

        .slot_cfg =
            I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
                I2S_DATA_BIT_WIDTH_16BIT,
                I2S_SLOT_MODE_STEREO),

        .gpio_cfg = {
            .mclk = BoardConfig::I2s::kMclk,
            .bclk = BoardConfig::I2s::kBclk,
            .ws = BoardConfig::I2s::kWordSelect,
            .dout = BoardConfig::I2s::kDataOut,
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

    i2s_chan_info_t channelInfo{};
    err = i2s_channel_get_info(tx_, &channelInfo);

    if (err != ESP_OK) {
        i2s_del_channel(tx_);
        tx_ = nullptr;
        return err;
    }

    dmaBufferSize_ = channelInfo.total_dma_buf_size;

    // Keep the NS4150 out of shutdown between samples. Short
    // transients otherwise overlap its analog start-up ramp and
    // sound quieter than long samples.
    err = gpio_set_level(
        BoardConfig::I2s::kAmplifierEnable,
        1);

    if (err != ESP_OK) {
        i2s_del_channel(tx_);
        tx_ = nullptr;
        return err;
    }

    vTaskDelay(pdMS_TO_TICKS(180));

    ESP_LOGI(TAG, "I2S TX initialized");
    ESP_LOGI(TAG, "Speaker amplifier ON and ready");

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
        codec_.SetPlaybackActive(false);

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

    if (codec_.SetPlaybackActive(true) != ESP_OK) {
        i2s_channel_disable(tx_);
        enabled_ = false;
        return false;
    }

    ESP_LOGI(TAG, "Audio: %lu Hz, stereo, 16 bit",
             static_cast<unsigned long>(sampleRate_));

    return true;
}


bool Esp32I2SAudioOutput::Write(
    const uint8_t* data,
    size_t size)
{
    if (!enabled_ || !data || size == 0) {
        return false;
    }

    // Stereo PCM16: 4 bytes per frame.
    if (size % 4 != 0) {
        ESP_LOGE(TAG, "Invalid stereo PCM size");
        return false;
    }

    // 256 stereo frames per buffer.
    uint8_t monoBuffer[1024];

    size_t offset = 0;

    while (offset < size) {
        size_t chunk = size - offset;

        if (chunk > sizeof(monoBuffer)) {
            chunk = sizeof(monoBuffer);
        }

        // Convert stereo L/R into dual-mono.
        for (size_t i = 0; i < chunk; i += 4) {
            const uint8_t* p = data + offset + i;

            // Decode little-endian signed PCM16.
            uint16_t leftBits =
                static_cast<uint16_t>(p[0]) |
                (static_cast<uint16_t>(p[1]) << 8);

            uint16_t rightBits =
                static_cast<uint16_t>(p[2]) |
                (static_cast<uint16_t>(p[3]) << 8);

            int32_t left = (leftBits < 0x8000)
                ? leftBits
                : static_cast<int32_t>(leftBits) - 65536;

            int32_t right = (rightBits < 0x8000)
                ? rightBits
                : static_cast<int32_t>(rightBits) - 65536;

            // Average both channels safely.
            int32_t mono = (left + right) / 2;

            uint16_t value =
                static_cast<uint16_t>(mono);

            uint8_t lo =
                static_cast<uint8_t>(value & 0xFF);

            uint8_t hi =
                static_cast<uint8_t>((value >> 8) & 0xFF);

            // Left channel = mono.
            monoBuffer[i] = lo;
            monoBuffer[i + 1] = hi;

            // Right channel = same mono.
            monoBuffer[i + 2] = lo;
            monoBuffer[i + 3] = hi;
        }

        size_t sent = 0;

        while (sent < chunk) {
            size_t written = 0;

            esp_err_t err = i2s_channel_write(
                tx_,
                monoBuffer + sent,
                chunk - sent,
                &written,
                100
            );

            if (err != ESP_OK || written == 0) {
                ESP_LOGE(TAG, "Mono I2S write failed");
                return false;
            }

            sent += written;
        }

        offset += chunk;
    }

    return true;
}

void Esp32I2SAudioOutput::Finish()
{
    if (!enabled_) {
        return;
    }

    // i2s_channel_write() returns after copying data into DMA,
    // not necessarily after it reaches the codec. Wait for at
    // most one complete DMA ring before disabling the channel.
    const uint64_t bytesPerSecond =
        static_cast<uint64_t>(sampleRate_) * 4U;

    if (bytesPerSecond != 0 && dmaBufferSize_ != 0) {
        const uint32_t drainMs = static_cast<uint32_t>(
            (static_cast<uint64_t>(dmaBufferSize_) * 1000U +
             bytesPerSecond - 1U) /
            bytesPerSecond
        ) + 2U;

        vTaskDelay(pdMS_TO_TICKS(drainMs));
    }

    Stop();
}



void Esp32I2SAudioOutput::Stop()
{
    if (!enabled_) {
        return;
    }

    codec_.SetPlaybackActive(false);
    i2s_channel_disable(tx_);
    enabled_ = false;

    ESP_LOGI(TAG, "Audio stopped");
}
