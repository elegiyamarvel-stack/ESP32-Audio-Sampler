#include "application/SamplerApplication.hpp"

#include "audio/AudioController.hpp"
#include "audio/AudioEngine.hpp"
#include "audio/ES8388Codec.hpp"
#include "audio/Esp32I2SAudioOutput.hpp"
#include "audio/PcmGainAudioOutput.hpp"
#include "audio/PlaybackRateAudioOutput.hpp"
#include "BoardConfig.hpp"
#include "display/DisplayController.hpp"
#include "drivers/DisplayManager.hpp"
#include "drivers/SdCardManager.hpp"
#include "input/InputController.hpp"
#include "model/AudioCommand.hpp"
#include "model/DisplayState.hpp"

#include "esp_log.h"
#include "freertos/task.h"

namespace {

const char* TAG = "AudioSampler";

constexpr UBaseType_t kAudioCommandQueueLength = 32;
constexpr uint32_t kAudioTaskStackSize = 12288;
constexpr UBaseType_t kAudioTaskPriority = 5;

}

bool SamplerApplication::Start()
{
    if (started_) {
        ESP_LOGE(TAG, "Sampler application already started");
        return false;
    }

    ESP_LOGI(TAG, "STARTING HARDWARE SAMPLER");

    if (!CreateQueues()) {
        return false;
    }

    if (xTaskCreate(
            AudioTaskEntry,
            "AudioTask",
            kAudioTaskStackSize,
            this,
            kAudioTaskPriority,
            nullptr) != pdPASS) {
        ESP_LOGE(TAG, "Cannot create AudioTask");
        return false;
    }

    started_ = true;
    return true;
}

bool SamplerApplication::CreateQueues()
{
    commandQueue_ = xQueueCreate(
        kAudioCommandQueueLength,
        sizeof(AudioCommand));

    if (!commandQueue_) {
        ESP_LOGE(TAG, "Cannot create command queue");
        return false;
    }

    displayQueue_ = xQueueCreate(
        1,
        sizeof(DisplayState));

    if (!displayQueue_) {
        ESP_LOGW(TAG, "Display queue unavailable");
    }

    return true;
}

bool SamplerApplication::InitializeI2c()
{
    i2c_master_bus_config_t busConfig = {};
    busConfig.i2c_port = BoardConfig::I2c::kPort;
    busConfig.sda_io_num = BoardConfig::I2c::kSda;
    busConfig.scl_io_num = BoardConfig::I2c::kScl;
    busConfig.clk_source = I2C_CLK_SRC_DEFAULT;
    busConfig.glitch_ignore_cnt =
        BoardConfig::I2c::kGlitchIgnoreCount;
    busConfig.flags.enable_internal_pullup =
        BoardConfig::I2c::kInternalPullups;

    const esp_err_t err =
        i2c_new_master_bus(&busConfig, &i2cBus_);

    if (err != ESP_OK) {
        ESP_LOGE(
            TAG,
            "I2C failed: %s",
            esp_err_to_name(err));
        return false;
    }

    i2cMutex_ = xSemaphoreCreateMutex();

    if (!i2cMutex_) {
        ESP_LOGE(TAG, "Cannot create I2C mutex");
        return false;
    }

    return true;
}

esp_err_t SamplerApplication::ProbeI2cAddress(
    uint8_t address) const
{
    const esp_err_t err =
        i2c_master_probe(i2cBus_, address, 100);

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

uint8_t SamplerApplication::DetectOledAddress() const
{
    ESP_LOGI(TAG, "OLED TEST STARTED");

    if (ProbeI2cAddress(
            BoardConfig::Devices::kOledPrimaryAddress) ==
        ESP_OK) {
        return BoardConfig::Devices::kOledPrimaryAddress;
    }

    if (ProbeI2cAddress(
            BoardConfig::Devices::kOledSecondaryAddress) ==
        ESP_OK) {
        return BoardConfig::Devices::kOledSecondaryAddress;
    }

    return 0;
}

void SamplerApplication::AudioTaskEntry(void* argument)
{
    auto* application =
        static_cast<SamplerApplication*>(argument);
    application->Run();
    vTaskDelete(nullptr);
}

void SamplerApplication::Run()
{
    ESP_LOGI(TAG, "AUDIO TASK STARTED");

    static SdCardManager sdCard;

    esp_err_t err = sdCard.Mount();

    if (err != ESP_OK) {
        ESP_LOGE(
            TAG,
            "SD mount failed: %s",
            esp_err_to_name(err));
        return;
    }

    ESP_LOGI(TAG, "microSD mounted");

    if (!InitializeI2c()) {
        return;
    }

    const uint8_t oledAddress = DetectOledAddress();

    static ES8388Codec codec(
        i2cBus_,
        i2cMutex_,
        BoardConfig::Devices::kEs8388Address,
        BoardConfig::I2c::kFrequencyHz);
    err = codec.Init();

    if (err != ESP_OK) {
        ESP_LOGE(
            TAG,
            "Codec failed: %s",
            esp_err_to_name(err));
        return;
    }

    static Esp32I2SAudioOutput output(codec);
    err = output.Init();

    if (err != ESP_OK) {
        ESP_LOGE(
            TAG,
            "I2S failed: %s",
            esp_err_to_name(err));
        return;
    }

    static DisplayManager display(i2cBus_, i2cMutex_);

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
        displayQueue_);
    static AudioController audioController(
        engine,
        pcmGain,
        playbackRate,
        codec,
        displayController,
        commandQueue_);
    static InputController inputController(
        i2cBus_,
        i2cMutex_,
        commandQueue_);

    if (!audioController.Init()) {
        ESP_LOGE(TAG, "Audio controller init failed");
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
        return;
    }

    if (!inputController.Start()) {
        ESP_LOGE(TAG, "Matrix task creation failed");
        return;
    }

    if (display.IsReady() &&
        displayQueue_ &&
        !displayController.Start()) {
        ESP_LOGW(TAG, "Display task creation failed");
    }

    ESP_LOGI(TAG, "SAMPLER READY: PRESS S1-S5");
    audioController.Run();
}
