#include "application/SamplerApplication.hpp"

#include "audio/AudioController.hpp"
#include "audio/AudioEngine.hpp"
#include "audio/ES8388Codec.hpp"
#include "audio/Esp32I2SAudioOutput.hpp"
#include "audio/PcmGainAudioOutput.hpp"
#include "audio/PlaybackRateAudioOutput.hpp"
#include "BoardConfig.hpp"
#include "display/DisplayController.hpp"
#include "diagnostics/SystemMonitor.hpp"
#include "drivers/DisplayManager.hpp"
#include "drivers/SdCardManager.hpp"
#include "drivers/SettingsStorage.hpp"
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
    SystemMonitor::ReportResetReason(errors_);

    if (!CreateQueues()) {
        return false;
    }

    if (xTaskCreate(
            AudioTaskEntry,
            "AudioTask",
            kAudioTaskStackSize,
            this,
            kAudioTaskPriority,
            &audioTaskHandle_) != pdPASS) {
        ReportSystemError(
            ErrorCode::TaskCreateFailed,
            ErrorDomain::FreeRtos,
            ErrorSeverity::Fatal);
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
        ReportSystemError(
            ErrorCode::QueueCreateFailed,
            ErrorDomain::FreeRtos,
            ErrorSeverity::Fatal,
            0,
            0);
        ESP_LOGE(TAG, "Cannot create command queue");
        return false;
    }

    displayQueue_ = xQueueCreate(
        1,
        sizeof(DisplayState));

    if (!displayQueue_) {
        ReportSystemError(
            ErrorCode::QueueCreateFailed,
            ErrorDomain::FreeRtos,
            ErrorSeverity::Warning,
            0,
            1);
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
        ReportSystemError(
            ErrorCode::I2cBusInitFailed,
            ErrorDomain::I2c,
            ErrorSeverity::Fatal,
            err);
        ESP_LOGE(
            TAG,
            "I2C failed: %s",
            esp_err_to_name(err));
        return false;
    }

    i2cMutex_ = xSemaphoreCreateMutex();

    if (!i2cMutex_) {
        ReportSystemError(
            ErrorCode::MutexCreateFailed,
            ErrorDomain::FreeRtos,
            ErrorSeverity::Fatal);
        i2c_del_master_bus(i2cBus_);
        i2cBus_ = nullptr;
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

uint8_t SamplerApplication::DetectOledAddress()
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

    ReportSystemError(
        ErrorCode::DisplayInitFailed,
        ErrorDomain::Display,
        ErrorSeverity::Warning);
    return 0;
}

void SamplerApplication::ReportSystemError(
    ErrorCode code,
    ErrorDomain domain,
    ErrorSeverity severity,
    int32_t nativeCode,
    uint32_t context)
{
    errors_.Report(
        code,
        domain,
        severity,
        nativeCode,
        context,
        xTaskGetTickCount());

    if (severity == ErrorSeverity::Fatal) {
        systemStatus_.SetState(SystemState::Fatal);
    } else if (
        severity == ErrorSeverity::Recoverable) {
        systemStatus_.SetState(
            SystemState::Recovering);
    } else if (
        systemStatus_.GetState() !=
            SystemState::Fatal &&
        systemStatus_.GetState() !=
            SystemState::Recovering) {
        systemStatus_.SetState(
            SystemState::Degraded);
    }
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
    static SettingsStorage settings(errors_);
    uint8_t initialVolume =
        SettingsStorage::kDefaultVolumePercent;
    const bool settingsReady =
        settings.Init() == ESP_OK;

    if (settingsReady) {
        if (!settings.LoadVolume(initialVolume)) {
            initialVolume =
                SettingsStorage::kDefaultVolumePercent;
        }

        if (!settings.Start()) {
            ReportSystemError(
                ErrorCode::TaskCreateFailed,
                ErrorDomain::FreeRtos,
                ErrorSeverity::Warning,
                0,
                SystemMonitor::SettingsTask);
            ESP_LOGW(TAG, "Settings task creation failed");
        }
    }

    ESP_LOGI(
        TAG,
        "Startup volume: %u%%",
        static_cast<unsigned>(initialVolume));

    uint32_t sdRetryDelayMs = 1000;
    esp_err_t err = ESP_OK;

    while ((err = sdCard.Mount()) != ESP_OK) {
        ReportSystemError(
            ErrorCode::SdMountFailed,
            ErrorDomain::Storage,
            ErrorSeverity::Recoverable,
            err);
        ESP_LOGE(
            TAG,
            "SD mount failed: %s; retry in %lu ms",
            esp_err_to_name(err),
            static_cast<unsigned long>(
                sdRetryDelayMs));
        vTaskDelay(pdMS_TO_TICKS(sdRetryDelayMs));
        sdRetryDelayMs =
            sdRetryDelayMs >= 2500
                ? 5000
                : sdRetryDelayMs * 2;
    }

    errors_.Clear(ErrorCode::SdMountFailed);
    systemStatus_.SetState(SystemState::Starting);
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
        ReportSystemError(
            ErrorCode::CodecInitFailed,
            ErrorDomain::Codec,
            ErrorSeverity::Fatal,
            err);
        ESP_LOGE(
            TAG,
            "Codec failed: %s",
            esp_err_to_name(err));
        return;
    }

    err = codec.SetVolume(initialVolume);

    if (err != ESP_OK) {
        ReportSystemError(
            ErrorCode::CodecUpdateFailed,
            ErrorDomain::Codec,
            ErrorSeverity::Warning,
            err);
        ESP_LOGW(
            TAG,
            "Cannot restore volume: %s",
            esp_err_to_name(err));
    }

    static Esp32I2SAudioOutput output(codec);
    err = output.Init();

    if (err != ESP_OK) {
        ReportSystemError(
            ErrorCode::I2sInitFailed,
            ErrorDomain::I2s,
            ErrorSeverity::Fatal,
            err);
        codec.SetMuted(true);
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
            ReportSystemError(
                ErrorCode::DisplayInitFailed,
                ErrorDomain::Display,
                ErrorSeverity::Warning,
                err,
                oledAddress);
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
        displayQueue_,
        errors_,
        systemStatus_,
        BoardConfig::Devices::kOledPrimaryAddress,
        BoardConfig::Devices::kOledSecondaryAddress,
        BoardConfig::I2c::kFrequencyHz);
    static AudioController audioController(
        engine,
        pcmGain,
        playbackRate,
        codec,
        displayController,
        errors_,
        systemStatus_,
        sdCard,
        settings,
        commandQueue_);
    static InputController inputController(
        i2cBus_,
        i2cMutex_,
        errors_,
        systemStatus_,
        commandQueue_);

    if (!audioController.Init()) {
        ReportSystemError(
            ErrorCode::ApplicationInitFailed,
            ErrorDomain::Application,
            ErrorSeverity::Fatal);
        codec.SetMuted(true);

        if (display.IsReady()) {
            display.Show(
                "AUDIO SAMPLER",
                "SYSTEM FATAL",
                "APP INIT",
                "CHECK SERIAL");
        }

        ESP_LOGE(TAG, "Audio controller init failed");
        return;
    }

    err = inputController.Init(
        BoardConfig::Devices::kMcp23017Address,
        BoardConfig::I2c::kFrequencyHz);

    if (err != ESP_OK) {
        ReportSystemError(
            ErrorCode::InputInitFailed,
            ErrorDomain::Input,
            ErrorSeverity::Fatal,
            err);
        codec.SetMuted(true);

        if (display.IsReady()) {
            display.Show(
                "AUDIO SAMPLER",
                "SYSTEM FATAL",
                "INPUT INIT",
                "CHECK SERIAL");
        }

        ESP_LOGE(
            TAG,
            "Input controller init failed: %s",
            esp_err_to_name(err));
        return;
    }

    if (!inputController.Start()) {
        ReportSystemError(
            ErrorCode::TaskCreateFailed,
            ErrorDomain::FreeRtos,
            ErrorSeverity::Fatal,
            0,
            2);
        codec.SetMuted(true);

        if (display.IsReady()) {
            display.Show(
                "AUDIO SAMPLER",
                "SYSTEM FATAL",
                "INPUT TASK",
                "CHECK SERIAL");
        }

        ESP_LOGE(TAG, "Matrix task creation failed");
        return;
    }

    if (displayQueue_ &&
        !displayController.Start()) {
        ReportSystemError(
            ErrorCode::TaskCreateFailed,
            ErrorDomain::FreeRtos,
            ErrorSeverity::Warning,
            0,
            3);
        ESP_LOGW(TAG, "Display task creation failed");
    }

    static SystemMonitor systemMonitor(
        errors_,
        systemStatus_);

    if (!systemMonitor.Start(
            audioTaskHandle_,
            inputController.GetTaskHandle(),
            displayController.GetTaskHandle(),
            settings.GetTaskHandle())) {
        ReportSystemError(
            ErrorCode::TaskCreateFailed,
            ErrorDomain::FreeRtos,
            ErrorSeverity::Warning,
            0,
            SystemMonitor::MonitorTask);
        ESP_LOGW(TAG, "Health task creation failed");
    }

    if (systemStatus_.GetState() !=
            SystemState::Fatal &&
        systemStatus_.GetState() !=
            SystemState::Recovering) {
        systemStatus_.SetState(
            errors_.GetActiveCount() == 0
                ? SystemState::Ready
                : SystemState::Degraded);
    }

    ESP_LOGI(TAG, "SAMPLER READY: PRESS S1-S5");
    audioController.Run();
}
