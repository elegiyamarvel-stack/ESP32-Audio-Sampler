#include <cstdint>

#include "esp_err.h"
#include "esp_log.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "audio/AudioCommand.hpp"
#include "audio/AudioController.hpp"
#include "audio/AudioEngine.hpp"
#include "BoardConfig.hpp"
#include "display/DisplayController.hpp"
#include "drivers/DisplayManager.hpp"
#include "model/DisplayState.hpp"
#include "audio/PcmGainAudioOutput.hpp"
#include "audio/ES8388Codec.hpp"
#include "audio/Esp32I2SAudioOutput.hpp"
#include "input/InputController.hpp"
#include "audio/PlaybackRateAudioOutput.hpp"
#include "drivers/SdCardManager.hpp"

namespace {

const char* TAG = "AudioSampler";

constexpr UBaseType_t AUDIO_COMMAND_QUEUE_LENGTH = 32;

QueueHandle_t g_commands = nullptr;
QueueHandle_t g_displayQueue = nullptr;
SemaphoreHandle_t g_i2cMutex = nullptr;

esp_err_t ProbeI2cAddress(
    i2c_master_bus_handle_t bus,
    uint8_t address)
{
    const esp_err_t err =
        i2c_master_probe(bus, address, 100);

    if (err == ESP_OK) {
        ESP_LOGI(
            TAG,
            "I2C 0x%02X: %s",
            address,
            esp_err_to_name(err));
    } else if (err == ESP_ERR_NOT_FOUND) {
        ESP_LOGI(
            TAG,
            "I2C 0x%02X: not found",
            address);
    } else {
        ESP_LOGW(
            TAG,
            "I2C 0x%02X: %s",
            address,
            esp_err_to_name(err));
    }

    return err;
}

void AudioTask(void*)
{
    ESP_LOGI(TAG, "AUDIO TASK STARTED");

    static SdCardManager sdCard;

    esp_err_t err = sdCard.Mount();

    if (err != ESP_OK) {
        ESP_LOGE(
            TAG,
            "SD mount failed: %s",
            esp_err_to_name(err));
        vTaskDelete(nullptr);
        return;
    }

    ESP_LOGI(TAG, "microSD mounted");

    i2c_master_bus_config_t busConfig = {};
    busConfig.i2c_port = BoardConfig::I2c::kPort;
    busConfig.sda_io_num = BoardConfig::I2c::kSda;
    busConfig.scl_io_num = BoardConfig::I2c::kScl;
    busConfig.clk_source = I2C_CLK_SRC_DEFAULT;
    busConfig.glitch_ignore_cnt =
        BoardConfig::I2c::kGlitchIgnoreCount;
    busConfig.flags.enable_internal_pullup =
        BoardConfig::I2c::kInternalPullups;

    i2c_master_bus_handle_t bus = nullptr;
    err = i2c_new_master_bus(&busConfig, &bus);

    if (err != ESP_OK) {
        ESP_LOGE(
            TAG,
            "I2C failed: %s",
            esp_err_to_name(err));
        vTaskDelete(nullptr);
        return;
    }

    g_i2cMutex = xSemaphoreCreateMutex();

    if (!g_i2cMutex) {
        ESP_LOGE(TAG, "Cannot create I2C mutex");
        vTaskDelete(nullptr);
        return;
    }

    ESP_LOGI(TAG, "OLED TEST STARTED");

    const esp_err_t oledPrimaryProbe =
        ProbeI2cAddress(
            bus,
            BoardConfig::Devices::kOledPrimaryAddress);

    uint8_t oledAddress = 0;

    if (oledPrimaryProbe == ESP_OK) {
        oledAddress =
            BoardConfig::Devices::kOledPrimaryAddress;
    } else {
        const esp_err_t oledSecondaryProbe =
            ProbeI2cAddress(
                bus,
                BoardConfig::Devices::
                    kOledSecondaryAddress);

        if (oledSecondaryProbe == ESP_OK) {
            oledAddress =
                BoardConfig::Devices::
                    kOledSecondaryAddress;
        }
    }

    static ES8388Codec codec(
        bus,
        g_i2cMutex,
        BoardConfig::Devices::kEs8388Address,
        BoardConfig::I2c::kFrequencyHz);
    err = codec.Init();

    if (err != ESP_OK) {
        ESP_LOGE(
            TAG,
            "Codec failed: %s",
            esp_err_to_name(err));
        vTaskDelete(nullptr);
        return;
    }

    static Esp32I2SAudioOutput output(codec);
    err = output.Init();

    if (err != ESP_OK) {
        ESP_LOGE(
            TAG,
            "I2S failed: %s",
            esp_err_to_name(err));
        vTaskDelete(nullptr);
        return;
    }

    static DisplayManager display(bus, g_i2cMutex);

    if (oledAddress != 0) {
        err = display.Init(
            oledAddress,
            BoardConfig::I2c::kFrequencyHz);

        if (err == ESP_OK) {
            err = display.Show(
                "AUDIO SAMPLER",
                "-------------",
                "OLED CONNECTED",
                "SYSTEM READY");
        }

        if (err == ESP_OK) {
            ESP_LOGI(
                TAG,
                "OLED initialized at 0x%02X",
                oledAddress);
        } else {
            ESP_LOGW(
                TAG,
                "OLED initialization failed: %s",
                esp_err_to_name(err));
        }
    } else {
        ESP_LOGW(
            TAG,
            "OLED not found at 0x%02X or 0x%02X",
            BoardConfig::Devices::kOledPrimaryAddress,
            BoardConfig::Devices::kOledSecondaryAddress);
    }

    static PcmGainAudioOutput pcmGain(output);
    static PlaybackRateAudioOutput playbackRate(pcmGain);
    static AudioEngine engine(playbackRate);
    static DisplayController displayController(
        display,
        g_displayQueue);
    static AudioController audioController(
        engine,
        pcmGain,
        playbackRate,
        codec,
        displayController,
        g_commands);
    static InputController inputController(
        bus,
        g_i2cMutex,
        g_commands);

    if (!audioController.Init()) {
        ESP_LOGE(TAG, "Audio controller init failed");
        vTaskDelete(nullptr);
        return;
    }

    err = inputController.Init(
        BoardConfig::Devices::kMcp23017Address,
        BoardConfig::I2c::kFrequencyHz);

    if (err != ESP_OK) {
        ESP_LOGE(
            TAG,
            "Input controller init failed: %s",
            esp_err_to_name(err));
        vTaskDelete(nullptr);
        return;
    }

    if (!inputController.Start()) {
        ESP_LOGE(TAG, "Matrix task creation failed");
        vTaskDelete(nullptr);
        return;
    }

    if (display.IsReady() &&
        g_displayQueue &&
        !displayController.Start()) {
        ESP_LOGW(TAG, "Display task creation failed");
    }

    ESP_LOGI(TAG, "SAMPLER READY: PRESS S1-S5");
    audioController.Run();
}

}

extern "C" void app_main(void)
{
    ESP_LOGI(TAG, "STARTING HARDWARE SAMPLER");

    g_commands = xQueueCreate(
        AUDIO_COMMAND_QUEUE_LENGTH,
        sizeof(AudioCommand));

    if (!g_commands) {
        ESP_LOGE(TAG, "Cannot create command queue");
        return;
    }

    g_displayQueue = xQueueCreate(
        1,
        sizeof(DisplayState));

    if (!g_displayQueue) {
        ESP_LOGW(TAG, "Display queue unavailable");
    }

    if (xTaskCreate(
            AudioTask,
            "AudioTask",
            12288,
            nullptr,
            5,
            nullptr) != pdPASS) {
        ESP_LOGE(TAG, "Cannot create AudioTask");
    }
}
