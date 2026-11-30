
#include <cstdint>
#include <cstdio>

#include "esp_err.h"
#include "esp_log.h"
#include "esp_rom_sys.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

#include "Sample.hpp"
#include "WavReader.hpp"
#include "SdCardManager.hpp"
#include "AudioEngine.hpp"
#include "ES8388Codec.hpp"
#include "Esp32I2SAudioOutput.hpp"
#include "DspAudioOutput.hpp"
#include "DisplayManager.hpp"
#include "RotaryEncoder.hpp"
#include "VolumeControl.hpp"
#include "PitchControl.hpp"
#include "PlaybackRateAudioOutput.hpp"

static const char* TAG = "AudioSampler";

constexpr uint8_t MCP_ADDR = 0x27;

// MCP23017 registers (BANK = 0).
constexpr uint8_t IODIRA = 0x00;
constexpr uint8_t IODIRB = 0x01;
constexpr uint8_t GPPUA  = 0x0C;
constexpr uint8_t GPPUB  = 0x0D;
constexpr uint8_t GPIOA  = 0x12;
constexpr uint8_t GPIOB  = 0x13;
constexpr uint8_t OLATA  = 0x14;

constexpr uint8_t VOLUME_CLK_MASK = 1U << 5U;
constexpr uint8_t VOLUME_DT_MASK  = 1U << 6U;
constexpr uint8_t VOLUME_SW_MASK  = 1U << 7U;
constexpr uint8_t VOLUME_ENCODER_MASK =
    VOLUME_CLK_MASK |
    VOLUME_DT_MASK |
    VOLUME_SW_MASK;

constexpr uint8_t PITCH_CLK_MASK = 1U << 4U;
constexpr uint8_t PITCH_DT_MASK  = 1U << 5U;
constexpr uint8_t PITCH_SW_MASK  = 1U << 6U;
constexpr uint8_t PITCH_ENCODER_MASK =
    PITCH_CLK_MASK |
    PITCH_DT_MASK |
    PITCH_SW_MASK;

enum class AudioCommandType : uint8_t {
    SelectSample,
    PlayPause,
    Stop,
    Restart,
    VolumeUp,
    VolumeDown,
    ToggleMute,
    PitchUp,
    PitchDown,
    ResetPitch
};

struct AudioCommand {
    AudioCommandType type;
    uint8_t padId;
};

struct DisplaySnapshot {
    uint8_t padId;
    char sampleName[12];
    PlaybackState state;
    uint32_t positionMs;
    uint32_t durationMs;
    uint8_t volumePercent;
    bool muted;
    int8_t pitchSemitones;
};

struct DisplayTaskContext {
    DisplayManager* display;
};

struct MatrixTaskContext {
    i2c_master_bus_handle_t bus;
};

constexpr UBaseType_t AUDIO_COMMAND_QUEUE_LENGTH = 32;

static QueueHandle_t g_commands = nullptr;
static QueueHandle_t g_displayQueue = nullptr;
static SemaphoreHandle_t g_i2cMutex = nullptr;

static float GainForPad(uint8_t padId)
{
    return padId == 3 ? 1.5f : 1.0f;
}

static void PublishDisplaySnapshot(
    const AudioEngine& engine,
    const Sample* selectedSample,
    const VolumeControl& volume,
    const PitchControl& pitch)
{
    if (g_displayQueue == nullptr) {
        return;
    }

    DisplaySnapshot snapshot{};
    snapshot.state = engine.GetState();
    snapshot.positionMs = engine.GetPositionMs();
    snapshot.durationMs = engine.GetDurationMs();
    snapshot.volumePercent = volume.GetPercent();
    snapshot.muted = volume.IsMuted();
    snapshot.pitchSemitones = pitch.GetSemitones();

    if (selectedSample != nullptr) {
        snapshot.padId = selectedSample->padId;
        std::snprintf(
            snapshot.sampleName,
            sizeof(snapshot.sampleName),
            "%s",
            selectedSample->name.c_str());
    }

    xQueueOverwrite(g_displayQueue, &snapshot);
}

static void DisplayTask(void* argument)
{
    auto* context =
        static_cast<DisplayTaskContext*>(argument);

    while (true) {
        DisplaySnapshot snapshot{};

        if (xQueueReceive(
                g_displayQueue,
                &snapshot,
                portMAX_DELAY) != pdTRUE) {
            continue;
        }

        char sampleLine[22] = "PAD --";
        char positionLine[22] = "00:00 / 00:00";
        char volumeLine[22] = "VOL 95%";
        char pitchLine[22] = "PITCH 0 ST";
        const char* stateText = "STOPPED";

        if (snapshot.padId != 0) {
            std::snprintf(
                sampleLine,
                sizeof(sampleLine),
                "PAD %02u %s",
                static_cast<unsigned>(snapshot.padId),
                snapshot.sampleName);
        }

        switch (snapshot.state) {
            case PlaybackState::Playing:
                stateText = "PLAYING";
                break;
            case PlaybackState::Paused:
                stateText = "PAUSED";
                break;
            case PlaybackState::Stopped:
                stateText = "STOPPED";
                break;
        }

        if (snapshot.durationMs > 2000U) {
            const uint32_t positionSeconds =
                snapshot.positionMs / 1000U;
            const uint32_t durationSeconds =
                (snapshot.durationMs + 500U) / 1000U;

            std::snprintf(
                positionLine,
                sizeof(positionLine),
                "%02lu:%02lu / %02lu:%02lu",
                static_cast<unsigned long>(
                    positionSeconds / 60U),
                static_cast<unsigned long>(
                    positionSeconds % 60U),
                static_cast<unsigned long>(
                    durationSeconds / 60U),
                static_cast<unsigned long>(
                    durationSeconds % 60U));
        } else {
            positionLine[0] = '\0';
        }

        if (snapshot.muted) {
            std::snprintf(
                volumeLine,
                sizeof(volumeLine),
                "VOL MUTE %u%%",
                static_cast<unsigned>(
                    snapshot.volumePercent));
        } else {
            std::snprintf(
                volumeLine,
                sizeof(volumeLine),
                "VOL %u%%",
                static_cast<unsigned>(
                    snapshot.volumePercent));
        }

        if (snapshot.pitchSemitones == 0) {
            std::snprintf(
                pitchLine,
                sizeof(pitchLine),
                "PITCH 0 ST");
        } else {
            std::snprintf(
                pitchLine,
                sizeof(pitchLine),
                "PITCH %+03d ST",
                static_cast<int>(
                    snapshot.pitchSemitones));
        }

        const esp_err_t err = context->display->Show(
            "AUDIO SAMPLER",
            sampleLine,
            stateText,
            positionLine,
            volumeLine,
            pitchLine);

        if (err != ESP_OK) {
            ESP_LOGW(TAG, "OLED updates disabled");
            vTaskDelete(nullptr);
            return;
        }
    }
}

static bool SendAudioCommand(
    AudioCommandType type,
    uint8_t padId = 0)
{
    const AudioCommand command{type, padId};

    if (type == AudioCommandType::Stop) {
        // Discard commands that preceded Stop. Commands queued
        // after this point must remain available to AudioTask.
        xQueueReset(g_commands);

        if (xQueueSendToFront(
                g_commands, &command, 0) == pdTRUE) {
            return true;
        }

        // Stop has priority. If the queue is full, discard
        // one older command and place Stop at the front.
        AudioCommand discarded{};
        xQueueReceive(g_commands, &discarded, 0);

        if (xQueueSendToFront(
                g_commands, &command, 0) == pdTRUE) {
            ESP_LOGW(TAG,
                     "Audio queue full: older command dropped");
            return true;
        }
    } else if (xQueueSend(
                   g_commands, &command, 0) == pdTRUE) {
        return true;
    }

    ESP_LOGW(TAG, "Audio command queue full");
    return false;
}

static esp_err_t ProbeI2cAddress(
    i2c_master_bus_handle_t bus,
    uint8_t address)
{
    const esp_err_t err =
        i2c_master_probe(bus, address, 100);

    if (err == ESP_OK) {
        ESP_LOGI(TAG, "I2C 0x%02X: %s",
                 address, esp_err_to_name(err));
    } else {
        ESP_LOGW(TAG, "I2C 0x%02X: %s",
                 address, esp_err_to_name(err));
    }

    return err;
}

static esp_err_t WriteReg(
    i2c_master_dev_handle_t dev,
    uint8_t reg,
    uint8_t value)
{
    uint8_t data[2] = {reg, value};

    return i2c_master_transmit(
        dev, data, sizeof(data), 100);
}

static esp_err_t ReadReg(
    i2c_master_dev_handle_t dev,
    uint8_t reg,
    uint8_t& value)
{
    return i2c_master_transmit_receive(
        dev, &reg, 1, &value, 1, 100);
}

static esp_err_t InitMatrix(
    i2c_master_dev_handle_t dev)
{
    // All PA rows start as inputs.
    esp_err_t err = WriteReg(dev, OLATA, 0x00);
    if (err != ESP_OK) return err;

    err = WriteReg(dev, IODIRA, 0xFF);
    if (err != ESP_OK) return err;

    // All PB columns are inputs.
    err = WriteReg(dev, IODIRB, 0xFF);
    if (err != ESP_OK) return err;

    // Preserve unrelated Port B pull-ups. PB0-PB3 belong to the
    // matrix; PB4-PB6 belong to the pitch encoder.
    uint8_t pullupsB = 0;
    err = ReadReg(dev, GPPUB, pullupsB);
    if (err != ESP_OK) return err;

    pullupsB = static_cast<uint8_t>(
        pullupsB | 0x0FU | PITCH_ENCODER_MASK);

    err = WriteReg(dev, GPPUB, pullupsB);
    if (err != ESP_OK) return err;

    // Preserve unrelated GPA pull-ups and enable them only for
    // the encoder inputs on GPA5 (CLK), GPA6 (DT), GPA7 (SW).
    uint8_t pullupsA = 0;
    err = ReadReg(dev, GPPUA, pullupsA);
    if (err != ESP_OK) return err;

    pullupsA = static_cast<uint8_t>(
        pullupsA | VOLUME_ENCODER_MASK);

    return WriteReg(dev, GPPUA, pullupsA);
}

static esp_err_t ScanMatrix(
    i2c_master_dev_handle_t dev,
    uint16_t& pressed)
{
    pressed = 0;

    for (int row = 0; row < 4; ++row) {

        // Selected row = output LOW.
        // Remaining rows = high impedance.
        uint8_t direction =
            static_cast<uint8_t>(
                0xFFu ^ (1u << row));

        esp_err_t err =
            WriteReg(dev, IODIRA, direction);

        if (err != ESP_OK) return err;

        esp_rom_delay_us(100);

        uint8_t columns = 0xFF;
        err = ReadReg(dev, GPIOB, columns);

        if (err != ESP_OK) {
            WriteReg(dev, IODIRA, 0xFF);
            return err;
        }

        for (int col = 0; col < 4; ++col) {
            if ((columns & (1u << col)) == 0) {
                int index = row * 4 + col;
                pressed |= static_cast<uint16_t>(
                    1u << index);
            }
        }
    }

    return WriteReg(dev, IODIRA, 0xFF);
}

// Reads buttons without blocking playback.
static void MatrixTask(void* argument)
{
    auto* context =
        static_cast<MatrixTaskContext*>(argument);
    const auto bus = context->bus;

    i2c_device_config_t cfg = {};
    cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    cfg.device_address = MCP_ADDR;
    cfg.scl_speed_hz = 100000;

    i2c_master_dev_handle_t dev = nullptr;

    esp_err_t err =
        i2c_master_bus_add_device(bus, &cfg, &dev);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "MCP add failed: %s",
                 esp_err_to_name(err));
        vTaskDelete(nullptr);
        return;
    }

    if (xSemaphoreTake(
            g_i2cMutex, portMAX_DELAY) != pdTRUE) {
        ESP_LOGE(TAG, "Cannot lock I2C for matrix init");
        vTaskDelete(nullptr);
        return;
    }

    err = InitMatrix(dev);
    xSemaphoreGive(g_i2cMutex);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Matrix init failed: %s",
                 esp_err_to_name(err));
        vTaskDelete(nullptr);
        return;
    }

    ESP_LOGI(TAG, "MATRIX READY");
    ESP_LOGI(TAG,
             "VOLUME ENCODER READY: GPA5/GPA6/GPA7");
    ESP_LOGI(TAG,
             "PITCH ENCODER READY: GPB4/GPB5/GPB6");

    RotaryEncoder volumeEncoder;
    RotaryEncoder pitchEncoder;
    bool pressedLatched[16] = {};
    bool releasePending[16] = {};
    TickType_t releaseStarted[16] = {};

    const TickType_t releaseDebounce =
        pdMS_TO_TICKS(15);

    while (true) {
        uint16_t pressed = 0;
        uint8_t volumePins = VOLUME_ENCODER_MASK;
        uint8_t pitchPins = PITCH_ENCODER_MASK;

        if (xSemaphoreTake(
                g_i2cMutex, portMAX_DELAY) != pdTRUE) {
            ESP_LOGE(TAG, "Cannot lock I2C for matrix scan");
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }

        err = ScanMatrix(dev, pressed);

        if (err == ESP_OK) {
            err = ReadReg(dev, GPIOA, volumePins);
        }

        if (err == ESP_OK) {
            err = ReadReg(dev, GPIOB, pitchPins);
        }

        xSemaphoreGive(g_i2cMutex);

        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Matrix scan error: %s",
                     esp_err_to_name(err));
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }

        TickType_t now = xTaskGetTickCount();
        const uint32_t nowMs = static_cast<uint32_t>(
            now * portTICK_PERIOD_MS);
        const RotaryEncoderUpdate volumeUpdate =
            volumeEncoder.Update(
                (volumePins & VOLUME_CLK_MASK) != 0,
                (volumePins & VOLUME_DT_MASK) != 0,
                (volumePins & VOLUME_SW_MASK) == 0,
                nowMs);
        const RotaryEncoderUpdate pitchUpdate =
            pitchEncoder.Update(
                (pitchPins & PITCH_CLK_MASK) != 0,
                (pitchPins & PITCH_DT_MASK) != 0,
                (pitchPins & PITCH_SW_MASK) == 0,
                nowMs);

        if (volumeUpdate.steps > 0) {
            ESP_LOGI(TAG, "ENCODER: clockwise");
            SendAudioCommand(AudioCommandType::VolumeUp);
        } else if (volumeUpdate.steps < 0) {
            ESP_LOGI(TAG, "ENCODER: counterclockwise");
            SendAudioCommand(AudioCommandType::VolumeDown);
        }

        if (volumeUpdate.buttonPressed) {
            ESP_LOGI(TAG, "ENCODER: button pressed");
            SendAudioCommand(AudioCommandType::ToggleMute);
        }

        if (pitchUpdate.steps > 0) {
            ESP_LOGI(TAG, "PITCH ENCODER: clockwise");
            SendAudioCommand(AudioCommandType::PitchUp);
        } else if (pitchUpdate.steps < 0) {
            ESP_LOGI(
                TAG, "PITCH ENCODER: counterclockwise");
            SendAudioCommand(AudioCommandType::PitchDown);
        }

        if (pitchUpdate.buttonPressed) {
            ESP_LOGI(TAG, "PITCH ENCODER: button pressed");
            SendAudioCommand(AudioCommandType::ResetPitch);
        }

        for (int i = 0; i < 16; ++i) {
            const bool current =
                (pressed & (1u << i)) != 0;

            if (!current) {
                if (!pressedLatched[i]) {
                    continue;
                }

                if (!releasePending[i]) {
                    releasePending[i] = true;
                    releaseStarted[i] = now;
                } else if (
                    now - releaseStarted[i] >=
                        releaseDebounce) {
                    pressedLatched[i] = false;
                    releasePending[i] = false;
                }

                continue;
            }

            releasePending[i] = false;

            if (pressedLatched[i]) {
                continue;
            }

            // Trigger on the first observed press. Debouncing the
            // release prevents contact bounce from retriggering.
            pressedLatched[i] = true;
            ESP_LOGI(TAG, "S%d PRESSED", i + 1);

            if (i < 5) {
                const uint8_t pad =
                    static_cast<uint8_t>(i + 1);

                SendAudioCommand(
                    AudioCommandType::SelectSample,
                    pad);
            } else if (i == 5) {
                SendAudioCommand(
                    AudioCommandType::PlayPause);
            } else if (i == 6) {
                SendAudioCommand(
                    AudioCommandType::Stop);
            } else if (i == 7) {
                SendAudioCommand(
                    AudioCommandType::Restart);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(2));
    }
}

// Initializes the audio chain and plays WAV files.
static void AudioTask(void* argument)
{
    ESP_LOGI(TAG, "AUDIO TASK STARTED");

    static SdCardManager sdCard;

    esp_err_t err = sdCard.Mount();

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SD mount failed: %s",
                 esp_err_to_name(err));
        vTaskDelete(nullptr);
        return;
    }

    ESP_LOGI(TAG, "microSD mounted");

    i2c_master_bus_config_t busCfg = {};
    busCfg.i2c_port = I2C_NUM_0;
    busCfg.sda_io_num = GPIO_NUM_18;
    busCfg.scl_io_num = GPIO_NUM_23;
    busCfg.clk_source = I2C_CLK_SRC_DEFAULT;
    busCfg.glitch_ignore_cnt = 7;
    busCfg.flags.enable_internal_pullup = true;

    i2c_master_bus_handle_t bus = nullptr;

    err = i2c_new_master_bus(&busCfg, &bus);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2C failed: %s",
                 esp_err_to_name(err));
        vTaskDelete(nullptr);
        return;
    }

    g_i2cMutex = xSemaphoreCreateMutex();

    if (g_i2cMutex == nullptr) {
        ESP_LOGE(TAG, "Cannot create I2C mutex");
        vTaskDelete(nullptr);
        return;
    }

    ESP_LOGI(TAG, "OLED TEST STARTED");

    const esp_err_t codecProbe =
        ProbeI2cAddress(bus, 0x10);
    const esp_err_t matrixProbe =
        ProbeI2cAddress(bus, MCP_ADDR);
    const esp_err_t oled3cProbe =
        ProbeI2cAddress(bus, 0x3C);
    const esp_err_t oled3dProbe =
        ProbeI2cAddress(bus, 0x3D);

    uint8_t oledAddress = 0;

    if (oled3cProbe == ESP_OK) {
        oledAddress = 0x3C;
    } else if (oled3dProbe == ESP_OK) {
        oledAddress = 0x3D;
    }

    if (codecProbe != ESP_OK) {
        ESP_LOGW(TAG,
                 "ES8388 was not detected during probe");
    }

    if (matrixProbe != ESP_OK) {
        ESP_LOGW(TAG,
                 "MCP23017 was not detected during probe");
    }

    static ES8388Codec codec(bus, g_i2cMutex);

    err = codec.Init();

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Codec failed: %s",
                 esp_err_to_name(err));
        vTaskDelete(nullptr);
        return;
    }

    VolumeControl volume(codec.GetVolume());
    PitchControl pitch;
    ESP_LOGI(
        TAG,
        "VOLUME READY: %u%%",
        static_cast<unsigned>(volume.GetPercent()));

    static Esp32I2SAudioOutput output(codec);

    err = output.Init();

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2S failed: %s",
                 esp_err_to_name(err));
        vTaskDelete(nullptr);
        return;
    }

    static DisplayManager display(bus, g_i2cMutex);

    if (oledAddress != 0) {
        err = display.Init(oledAddress);

        if (err == ESP_OK) {
            err = display.Show(
                "AUDIO SAMPLER",
                "-------------",
                "OLED CONNECTED",
                "SYSTEM READY"
            );
        }

        if (err == ESP_OK) {
            ESP_LOGI(TAG,
                     "OLED initialized at 0x%02X",
                     oledAddress);
        } else {
            ESP_LOGW(TAG,
                     "OLED initialization failed: %s",
                     esp_err_to_name(err));
        }
    } else {
        ESP_LOGW(TAG,
                 "OLED not found at 0x3C or 0x3D");
    }

    static DspAudioOutput dsp(output);
    dsp.SetGain(1.0f);
    dsp.SetFilterEnabled(false);
    dsp.SetSilenced(
        volume.IsMuted() ||
        volume.GetPercent() == 0);

    static PlaybackRateAudioOutput playbackRate(dsp);
    playbackRate.SetSemitones(pitch.GetSemitones());

    static AudioEngine engine(playbackRate);

    Sample samples[5] = {
        {1, "KICK", "/sdcard/pad1.wav"},
        {2, "SNARE", "/sdcard/pad2.wav"},
        {3, "HIHAT", "/sdcard/pad3.wav"},
        {4, "CLAP", "/sdcard/pad4.wav"},
        {5, "LOOP", "/sdcard/pad5.wav"}
    };

    for (auto& sample : samples) {
        WavReader reader;
        WavInfo info{};

        if (reader.ReadHeader(sample.path, info)) {
            continue;
        }

        const std::string alternatePath =
            sample.path + ".wav";

        if (reader.ReadHeader(alternatePath, info)) {
            sample.path = alternatePath;
        } else {
            ESP_LOGW(TAG,
                     "No valid WAV for PAD %u",
                     static_cast<unsigned>(sample.padId));
        }
    }

    static MatrixTaskContext matrixContext{
        bus
    };

    if (xTaskCreate(
            MatrixTask,
            "MatrixTask",
            6144,
            &matrixContext,
            4,
            nullptr) != pdPASS) {

        ESP_LOGE(TAG, "Matrix task creation failed");
        vTaskDelete(nullptr);
        return;
    }

    ESP_LOGI(TAG, "SAMPLER READY: PRESS S1-S5");

    static DisplayTaskContext displayContext{
        &display
    };

    if (display.IsReady() &&
        g_displayQueue != nullptr &&
        xTaskCreate(
            DisplayTask,
            "DisplayTask",
            4096,
            &displayContext,
            3,
            nullptr) != pdPASS) {
        ESP_LOGW(TAG, "Display task creation failed");
    }

    const Sample* selectedSample = nullptr;
    TickType_t lastDisplayPublish = 0;

    auto processCommand =
        [&](const AudioCommand& command) {
        switch (command.type) {
            case AudioCommandType::SelectSample: {
                if (command.padId < 1 ||
                    command.padId > 5) {
                    ESP_LOGW(TAG,
                             "Invalid PAD command: %u",
                             static_cast<unsigned>(
                                 command.padId));
                    break;
                }

                selectedSample =
                    &samples[command.padId - 1];

                ESP_LOGI(TAG, "PLAY PAD %u: %s",
                         static_cast<unsigned>(
                             command.padId),
                         selectedSample->name.c_str());

                dsp.SetGain(
                    GainForPad(selectedSample->padId));

                if (!engine.Start(*selectedSample)) {
                    ESP_LOGE(TAG,
                             "Cannot start PAD %u",
                             static_cast<unsigned>(
                                 command.padId));
                }
                break;
            }

            case AudioCommandType::PlayPause:
                if (engine.GetState() ==
                    PlaybackState::Playing) {
                    if (engine.Pause()) {
                        ESP_LOGI(TAG, "Playback paused");
                    }
                } else if (engine.GetState() ==
                           PlaybackState::Paused) {
                    if (engine.Resume()) {
                        ESP_LOGI(TAG, "Playback resumed");
                    } else {
                        ESP_LOGE(TAG, "Resume failed");
                    }
                } else if (selectedSample == nullptr) {
                    ESP_LOGW(TAG,
                             "Play ignored: no sample selected");
                } else {
                    dsp.SetGain(
                        GainForPad(selectedSample->padId));

                    if (!engine.Restart()) {
                        ESP_LOGE(TAG, "Play failed");
                    }
                }
                break;

            case AudioCommandType::Stop:
                engine.Stop();
                ESP_LOGI(TAG, "Playback stopped");
                break;

            case AudioCommandType::Restart:
                if (selectedSample == nullptr) {
                    ESP_LOGW(TAG,
                             "Restart ignored: no sample selected");
                } else {
                    dsp.SetGain(
                        GainForPad(selectedSample->padId));

                    if (engine.Restart()) {
                        ESP_LOGI(TAG, "Playback restarted");
                    } else {
                        ESP_LOGE(TAG, "Restart failed");
                    }
                }
                break;

            case AudioCommandType::VolumeUp:
            case AudioCommandType::VolumeDown: {
                VolumeControl next = volume;
                const bool changed =
                    command.type ==
                        AudioCommandType::VolumeUp
                    ? next.Increase(5)
                    : next.Decrease(5);

                if (!changed) {
                    break;
                }

                const esp_err_t volumeError =
                    codec.SetVolume(next.GetPercent());

                if (volumeError == ESP_OK) {
                    volume = next;
                    dsp.SetSilenced(
                        volume.IsMuted() ||
                        volume.GetPercent() == 0);
                    ESP_LOGI(
                        TAG,
                        "VOLUME: %u%%",
                        static_cast<unsigned>(
                            volume.GetPercent()));
                } else {
                    ESP_LOGE(
                        TAG,
                        "Volume update failed: %s",
                        esp_err_to_name(volumeError));
                }
                break;
            }

            case AudioCommandType::ToggleMute: {
                VolumeControl next = volume;
                next.ToggleMute();

                const esp_err_t muteError =
                    codec.SetMuted(next.IsMuted());

                if (muteError == ESP_OK) {
                    volume = next;
                    dsp.SetSilenced(
                        volume.IsMuted() ||
                        volume.GetPercent() == 0);
                    ESP_LOGI(
                        TAG,
                        "VOLUME: %s (%u%% saved)",
                        volume.IsMuted()
                            ? "MUTED"
                            : "UNMUTED",
                        static_cast<unsigned>(
                            volume.GetPercent()));
                } else {
                    ESP_LOGE(
                        TAG,
                        "Mute update failed: %s",
                        esp_err_to_name(muteError));
                }
                break;
            }

            case AudioCommandType::PitchUp:
            case AudioCommandType::PitchDown: {
                PitchControl next = pitch;
                const bool changed =
                    command.type ==
                        AudioCommandType::PitchUp
                    ? next.Increase()
                    : next.Decrease();

                if (!changed) {
                    break;
                }

                pitch = next;
                playbackRate.SetSemitones(
                    pitch.GetSemitones());

                ESP_LOGI(
                    TAG,
                    "PITCH: %+d ST (rate %.4f)",
                    static_cast<int>(
                        pitch.GetSemitones()),
                    static_cast<double>(
                        playbackRate.GetRate()));
                break;
            }

            case AudioCommandType::ResetPitch:
                if (pitch.Reset()) {
                    playbackRate.SetSemitones(0);
                    ESP_LOGI(TAG, "PITCH: 0 ST (reset)");
                }
                break;
        }

        PublishDisplaySnapshot(
            engine, selectedSample, volume, pitch);
        lastDisplayPublish = xTaskGetTickCount();
    };

    PublishDisplaySnapshot(
        engine, selectedSample, volume, pitch);

    while (true) {
        AudioCommand command{};
        const TickType_t wait =
            engine.GetState() == PlaybackState::Playing
                ? 0
                : portMAX_DELAY;

        if (xQueueReceive(
                g_commands, &command, wait) == pdTRUE) {
            processCommand(command);
            continue;
        }

        const PlaybackStepResult result =
            engine.ProcessBlock();

        if (result == PlaybackStepResult::Finished) {
            ESP_LOGI(TAG, "Playback finished");
            PublishDisplaySnapshot(
                engine, selectedSample, volume, pitch);
        } else if (result == PlaybackStepResult::Error) {
            ESP_LOGE(TAG, "Playback failed");
            PublishDisplaySnapshot(
                engine, selectedSample, volume, pitch);
        }

        const TickType_t now = xTaskGetTickCount();

        if (engine.GetState() == PlaybackState::Playing &&
            now - lastDisplayPublish >=
                pdMS_TO_TICKS(500)) {
            PublishDisplaySnapshot(
                engine, selectedSample, volume, pitch);
            lastDisplayPublish = now;
        }
    }
}

extern "C" void app_main(void)
{
    ESP_LOGI(TAG, "STARTING HARDWARE SAMPLER");

    g_commands = xQueueCreate(
        AUDIO_COMMAND_QUEUE_LENGTH,
        sizeof(AudioCommand));

    if (g_commands == nullptr) {
        ESP_LOGE(TAG, "Cannot create command queue");
        return;
    }

    g_displayQueue = xQueueCreate(
        1, sizeof(DisplaySnapshot));

    if (g_displayQueue == nullptr) {
        ESP_LOGW(TAG,
                 "Display queue unavailable");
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
