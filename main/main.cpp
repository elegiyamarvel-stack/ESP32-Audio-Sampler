
#include <cstdint>
#include <cstdio>
#include <string>

#include "esp_err.h"
#include "esp_log.h"
#include "driver/i2c_master.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#include "SampleManager.hpp"
#include "WavReader.hpp"
#include "SdCardManager.hpp"
#include "MCP23017.hpp"
#include "InputManager.hpp"
#include "AudioEngine.hpp"
#include "DspAudioOutput.hpp"
#include "ES8388Codec.hpp"
#include "Esp32I2SAudioOutput.hpp"
#include "DisplayManager.hpp"
#include "ErrorManager.hpp"

static const char* TAG = "AudioSampler";

struct AudioEvent {
    uint8_t pad;
    bool success;
};

struct AudioTaskContext {
    AudioEngine* engine;
    SampleManager* samples;
    QueueHandle_t commands;
    QueueHandle_t events;
};

static bool FindValidSample(
    uint8_t pad,
    std::string& result)
{
    WavReader reader;

    const std::string base =
        "/sdcard/pad" + std::to_string(pad);

    const std::string paths[] = {
        base + ".wav",
        base + ".wav.wav"
    };

    for (const auto& path : paths) {
        WavInfo info{};

        if (reader.ReadHeader(path, info)) {
            result = path;

            ESP_LOGI(TAG,
                     "PAD %u: %s, %lu Hz, %u channels",
                     static_cast<unsigned>(pad),
                     path.c_str(),
                     static_cast<unsigned long>(
                         info.sampleRate),
                     static_cast<unsigned>(info.channels));

            return true;
        }
    }

    return false;
}

static int RegisterSamples(SampleManager& samples)
{
    const char* names[] = {
        "Kick", "Snare", "HiHat", "Clap", "Loop"
    };

    int registered = 0;

    for (uint8_t pad = 1; pad <= 5; ++pad) {
        std::string path;

        if (FindValidSample(pad, path)) {
            samples.AssignSample({
                pad, names[pad - 1], path
            });

            ++registered;
        } else {
            ESP_LOGW(TAG,
                     "No valid WAV for PAD %u",
                     static_cast<unsigned>(pad));
        }
    }

    return registered;
}

static void AudioTask(void* argument)
{
    auto* context =
        static_cast<AudioTaskContext*>(argument);

    uint8_t pad = 0;

    while (true) {
        if (xQueueReceive(
                context->commands,
                &pad,
                portMAX_DELAY) != pdTRUE) {
            continue;
        }

        const Sample* sample =
            context->samples->GetSample(pad);

        if (!sample) {
            AudioEvent event{pad, false};
            xQueueOverwrite(context->events, &event);
            continue;
        }

        ESP_LOGI(TAG,
                 "Playing PAD %u: %s",
                 static_cast<unsigned>(pad),
                 sample->name.c_str());

        const bool success =
            context->engine->Play(*sample);

        AudioEvent event{pad, success};
        xQueueOverwrite(context->events, &event);

        ESP_LOGI(TAG, "PAD %u: %s",
                 static_cast<unsigned>(pad),
                 success ? "completed" : "stopped/failed");
    }
}

static void OnPadPressed(
    uint8_t pad, void* argument)
{
    auto* context =
        static_cast<AudioTaskContext*>(argument);

    context->engine->Stop();

    xQueueOverwrite(
        context->commands, &pad);

    ESP_LOGI(TAG, "PAD %u pressed",
             static_cast<unsigned>(pad));
}

extern "C" void app_main(void)
{
    ESP_LOGI(TAG, "Starting audio sampler");

    ErrorManager errors;
    SampleManager samples;

    // 1. Create the shared I2C bus.
    i2c_master_bus_config_t busConfig = {};
    busConfig.i2c_port = I2C_NUM_0;
    busConfig.sda_io_num = GPIO_NUM_18;
    busConfig.scl_io_num = GPIO_NUM_23;
    busConfig.clk_source = I2C_CLK_SRC_DEFAULT;
    busConfig.glitch_ignore_cnt = 7;
    busConfig.flags.enable_internal_pullup = true;

    i2c_master_bus_handle_t bus = nullptr;

    esp_err_t err = i2c_new_master_bus(
        &busConfig, &bus);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2C bus failed: %s",
                 esp_err_to_name(err));
        return;
    }

    // 2. Initialize OLED (optional).
    DisplayManager display(bus);

    err = display.Init(0x3C);

    if (err == ESP_OK) {
        display.Show(
            "AUDIO SAMPLER",
            "STARTING",
            "PLEASE WAIT",
            ""
        );
    } else {
        ESP_LOGW(TAG, "OLED unavailable: %s",
                 esp_err_to_name(err));
        // Continue without a display.
    }

    // 3. Mount microSD.
    SdCardManager sdCard;
    bool sdReady = (sdCard.Mount() == ESP_OK);

    if (!sdReady) {
        errors.Set(SamplerError::SdCardUnavailable);
        ESP_LOGE(TAG, "%s",
                 ErrorManager::ToString(errors.Get()));
    } else {
        const int count = RegisterSamples(samples);

        ESP_LOGI(TAG, "Registered samples: %d", count);

        if (count == 0) {
            errors.Set(SamplerError::FileNotFound);
        }
    }

    // 4. Initialize audio hardware.
    ES8388Codec codec(bus);
    Esp32I2SAudioOutput hardwareOutput(codec);

    bool audioReady = false;

    err = hardwareOutput.Init();

    if (err == ESP_OK) {
        err = codec.Init();

        if (err == ESP_OK) {
            audioReady = true;
        }
    }

    if (!audioReady) {
        errors.Set(SamplerError::CodecFailed);

        ESP_LOGE(TAG, "Audio hardware failed: %s",
                 esp_err_to_name(err));
    }

    // 5. Add DSP to the audio output chain.
    DspAudioOutput dsp(hardwareOutput);

    dsp.SetGain(0.8f);
    dsp.SetFilterEnabled(false);

    AudioEngine engine(dsp);

    // 6. Initialize MCP23017.
    MCP23017 expander(bus);

    bool inputReady =
        (expander.Init(0x27) == ESP_OK);

    if (!inputReady) {
        errors.Set(SamplerError::InputFailed);
        ESP_LOGW(TAG, "MCP23017 unavailable");
    }

    // 7. Create FreeRTOS command and event queues.
    QueueHandle_t commands =
        xQueueCreate(1, sizeof(uint8_t));

    QueueHandle_t events =
        xQueueCreate(1, sizeof(AudioEvent));

    if (!commands || !events) {
        ESP_LOGE(TAG, "Queue allocation failed");
        if (commands) vQueueDelete(commands);
        if (events) vQueueDelete(events);
        return;
    }

    AudioTaskContext context = {
        &engine, &samples, commands, events
    };

    // 8. Create audio task only when audio and SD
    // hardware are available.
    bool taskReady = false;

    if (audioReady && sdReady) {
        taskReady = xTaskCreate(
            AudioTask,
            "AudioTask",
            6144,
            &context,
            5,
            nullptr
        ) == pdPASS;
    }

    if (!taskReady) {
        ESP_LOGW(TAG, "Audio playback unavailable");
    }

    InputManager input(
        samples, OnPadPressed, &context);

    // 9. Track button state.
    uint16_t candidate = 0;
    uint16_t stable = 0;
    TickType_t changedAt = xTaskGetTickCount();

    uint8_t lastPad = 0;
    bool lastPlaybackOk = true;

    TickType_t lastDisplayUpdate = 0;

    ESP_LOGI(TAG, "Initialization finished");

    // 10. Main input and display loop.
    while (true) {
        if (inputReady) {
            uint16_t current = 0;

            err = expander.ReadButtons(current);

            if (err == ESP_OK) {
                if (current != candidate) {
                    candidate = current;
                    changedAt = xTaskGetTickCount();
                }

                if (candidate != stable &&
                    xTaskGetTickCount() - changedAt >=
                        pdMS_TO_TICKS(30)) {

                    const uint16_t newPresses =
                        static_cast<uint16_t>(
                            candidate & ~stable);

                    stable = candidate;

                    for (uint8_t pad = 1; pad <= 16; ++pad) {
                        if (!(newPresses &
                              (1U << (pad - 1)))) {
                            continue;
                        }

                        lastPad = pad;

                        if (taskReady) {
                            input.HandlePadPress(pad);
                        } else {
                            ESP_LOGW(TAG,
                                     "Playback unavailable");
                        }
                    }
                }
            } else {
                ESP_LOGE(TAG, "Input read failed: %s",
                         esp_err_to_name(err));
                errors.Set(SamplerError::InputFailed);
                inputReady = false;
            }
        }

        AudioEvent event{};

        while (xQueueReceive(
                   events, &event, 0) == pdTRUE) {
            lastPad = event.pad;
            lastPlaybackOk = event.success;

            if (!event.success) {
                ESP_LOGW(TAG,
                         "Playback stopped or failed");
            }
        }

        // Refresh OLED approximately twice per second.
        const TickType_t now = xTaskGetTickCount();

        if (display.IsReady() &&
            now - lastDisplayUpdate >=
                pdMS_TO_TICKS(500)) {

            char line1[22];
            char line2[22];
            char line3[22];
            char line4[22];

            std::snprintf(line1, sizeof(line1),
                          sdReady ? "SD OK" : "SD ERROR");

            std::snprintf(line2, sizeof(line2),
                          "PAD %u",
                          static_cast<unsigned>(lastPad));

            std::snprintf(line3, sizeof(line3),
                          "VOL 80%% LPF OFF");

            if (errors.Get() != SamplerError::None) {
                std::snprintf(
                    line4, sizeof(line4), "%s",
                    ErrorManager::ToString(errors.Get()));
            } else {
                std::snprintf(
                    line4, sizeof(line4), "%s",
                    lastPlaybackOk ? "READY" :
                                     "PLAY STOP");
            }

            err = display.Show(
                line1, line2, line3, line4);

            if (err != ESP_OK) {
                ESP_LOGW(TAG, "Display disabled");
            }

            lastDisplayUpdate = now;
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
