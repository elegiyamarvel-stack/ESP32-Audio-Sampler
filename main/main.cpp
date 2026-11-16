
#include <cstdint>

#include "esp_err.h"
#include "esp_log.h"

#include "driver/i2c_master.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#include "SampleManager.hpp"
#include "SdCardManager.hpp"
#include "MCP23017.hpp"
#include "InputManager.hpp"
#include "AudioEngine.hpp"
#include "ES8388Codec.hpp"
#include "Esp32I2SAudioOutput.hpp"

static const char* TAG = "AudioSampler";

struct AudioTaskContext {
    AudioEngine* engine;
    SampleManager* samples;
    QueueHandle_t queue;
};

// Executed in the dedicated FreeRTOS audio task.
static void AudioTask(void* argument)
{
    auto* context =
        static_cast<AudioTaskContext*>(argument);

    uint8_t pad = 0;

    while (true) {
        if (xQueueReceive(
                context->queue,
                &pad,
                portMAX_DELAY) != pdTRUE) {
            continue;
        }

        const Sample* sample =
            context->samples->GetSample(pad);

        if (!sample) {
            ESP_LOGW(TAG, "No sample for Pad %u",
                     static_cast<unsigned>(pad));
            continue;
        }

        ESP_LOGI(TAG, "Playing Pad %u: %s",
                 static_cast<unsigned>(pad),
                 sample->name.c_str());

        bool result = context->engine->Play(*sample);

        if (result) {
            ESP_LOGI(TAG, "Playback completed");
        } else {
            ESP_LOGW(TAG, "Playback stopped or failed");
        }
    }
}

// Called by InputManager on a button press.
static void OnPadPressed(
    uint8_t pad, void* argument)
{
    auto* context =
        static_cast<AudioTaskContext*>(argument);

    // Request interruption of the current sample.
    context->engine->Stop();

    // Keep only the latest pending pad.
    xQueueOverwrite(context->queue, &pad);

    ESP_LOGI(TAG, "Pad %u pressed",
             static_cast<unsigned>(pad));
}

extern "C" void app_main(void)
{
    ESP_LOGI(TAG, "Starting audio sampler");

    // 1. Register samples.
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

    // 2. Mount SD card.
    SdCardManager sdCard;

    esp_err_t err = sdCard.Mount();

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SD card unavailable");
        return;
    }

    ESP_LOGI(TAG, "SD card ready");

    // 3. Create shared I2C bus.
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

    // 4. Initialize I2S.
    ES8388Codec codec(bus);
    Esp32I2SAudioOutput output(codec);

    ESP_ERROR_CHECK(output.Init());

    // 5. Initialize codec.
    err = codec.Init();

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ES8388 init failed: %s",
                 esp_err_to_name(err));
        return;
    }

    // 6. Initialize MCP23017.
    MCP23017 expander(bus);

    err = expander.Init(0x27);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "MCP23017 init failed: %s",
                 esp_err_to_name(err));
        return;
    }

    // 7. Create audio engine.
    AudioEngine engine(output);

    // 8. Create a one-element command queue.
    QueueHandle_t audioQueue = xQueueCreate(
        1, sizeof(uint8_t));

    if (!audioQueue) {
        ESP_LOGE(TAG, "Audio queue creation failed");
        return;
    }

    AudioTaskContext context = {
        &engine,
        &samples,
        audioQueue
    };

    // 9. Start playback task.
    BaseType_t taskCreated = xTaskCreate(
        AudioTask,
        "AudioTask",
        6144,
        &context,
        5,
        nullptr
    );

    if (taskCreated != pdPASS) {
        ESP_LOGE(TAG, "Audio task creation failed");
        vQueueDelete(audioQueue);
        return;
    }

    InputManager input(
        samples, OnPadPressed, &context);

    ESP_LOGI(TAG, "Sampler initialized");

    // 10. Scan button matrix with debounce.
    uint16_t candidate = 0;
    uint16_t stable = 0;

    TickType_t changedAt = xTaskGetTickCount();

    while (true) {
        uint16_t current = 0;

        err = expander.ReadButtons(current);

        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Matrix read error: %s",
                     esp_err_to_name(err));

            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        if (current != candidate) {
            candidate = current;
            changedAt = xTaskGetTickCount();
        }

        if (candidate != stable &&
            (xTaskGetTickCount() - changedAt) >=
                pdMS_TO_TICKS(30)) {

            const uint16_t newPresses =
                static_cast<uint16_t>(
                    candidate & ~stable);

            stable = candidate;

            for (uint8_t pad = 1; pad <= 16; ++pad) {
                if (newPresses &
                    (1U << (pad - 1))) {
                    input.HandlePadPress(pad);
                }
            }
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
