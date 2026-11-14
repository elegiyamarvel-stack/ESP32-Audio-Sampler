
#include <cstdint>

#include "esp_log.h"
#include "driver/i2c_master.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "MCP23017.hpp"
#include "SampleManager.hpp"
#include "SdCardManager.hpp"
#include "WAVReader.hpp"

static const char* TAG = "AudioSampler";


static void CheckSamplesOnSdCard()
{
    SdCardManager sdCard;

    esp_err_t err = sdCard.Mount();

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Cannot access microSD");
        return;
    }

    WavReader reader;

    for (int pad = 1; pad <= 5; ++pad) {
        std::string path =
            "/sdcard/pad" + std::to_string(pad)
            + ".wav.wav";

        if (!sdCard.FileExists(path)) {
            ESP_LOGW(TAG, "Sample not found: %s",
                     path.c_str());
            continue;
        }

        WavInfo info{};

        if (!reader.ReadHeader(path, info)) {
            ESP_LOGE(TAG, "Unsupported WAV: %s",
                     path.c_str());
            continue;
        }

        const double duration =
            static_cast<double>(info.dataSize) * 8.0 /
            (info.sampleRate *
             info.channels *
             info.bitsPerSample);

        ESP_LOGI(TAG, "Sample %d: %s",
                 pad, path.c_str());

        ESP_LOGI(TAG, "  Channels: %u",
                 static_cast<unsigned>(info.channels));

        ESP_LOGI(TAG, "  Sample rate: %lu Hz",
                 static_cast<unsigned long>(info.sampleRate));

        ESP_LOGI(TAG, "  Bit depth: %u",
                 static_cast<unsigned>(info.bitsPerSample));

        ESP_LOGI(TAG, "  Duration: %.2f sec",
                 duration);
    }

    sdCard.Unmount();
}


extern "C" void app_main(void)
{
    ESP_LOGI(TAG, "Starting button matrix test");

    CheckSamplesOnSdCard();

    SampleManager samples;

    samples.AssignSample(
        {1, "Kick", "/sdcard/pad1.wav.wav"});
    samples.AssignSample(
        {2, "Snare", "/sdcard/pad2.wav.wav"});
    samples.AssignSample(
        {3, "HiHat", "/sdcard/pad3.wav.wav"});
    samples.AssignSample(
        {4, "Clap", "/sdcard/pad4.wav.wav"});
    samples.AssignSample(
        {5, "Loop", "/sdcard/pad5.wav.wav"});

    // Shared I2C bus for MCP23017 and ES8388.
    i2c_master_bus_config_t busConfig = {};
    busConfig.i2c_port = I2C_NUM_0;
    busConfig.sda_io_num = GPIO_NUM_18;
    busConfig.scl_io_num = GPIO_NUM_23;
    busConfig.clk_source = I2C_CLK_SRC_DEFAULT;
    busConfig.glitch_ignore_cnt = 7;
    busConfig.flags.enable_internal_pullup = true;

    i2c_master_bus_handle_t bus = nullptr;

    ESP_ERROR_CHECK(
        i2c_new_master_bus(&busConfig, &bus));

    MCP23017 expander(bus);

    esp_err_t err = expander.Init(0x27);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "MCP23017 initialization failed: %s",
                 esp_err_to_name(err));
        return;
    }

    ESP_LOGI(TAG, "MCP23017 initialized");

    uint16_t candidate = 0;
    uint16_t stable = 0;
    TickType_t changedAt = xTaskGetTickCount();

    while (true) {
        uint16_t current = 0;

        err = expander.ReadButtons(current);

        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Matrix read failed: %s",
                     esp_err_to_name(err));
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        if (current != candidate) {
            candidate = current;
            changedAt = xTaskGetTickCount();
        }

        // Debounce: accept changes stable for 30 ms.
        if (candidate != stable &&
            xTaskGetTickCount() - changedAt >=
                pdMS_TO_TICKS(30)) {

            uint16_t newPresses =
                static_cast<uint16_t>(
                    candidate & ~stable);

            stable = candidate;

            for (uint8_t pad = 1; pad <= 16; ++pad) {
                if (!(newPresses & (1U << (pad - 1)))) {
                    continue;
                }

                const Sample* sample = samples.GetSample(pad);

                if (sample) {
                    ESP_LOGI(TAG, "Pad %u -> %s",
                             static_cast<unsigned>(pad),
                             sample->name.c_str());
                } else {
                    ESP_LOGI(TAG, "Pad %u -> empty",
                             static_cast<unsigned>(pad));
                }
            }
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
