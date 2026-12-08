#pragma once

#include <cstdint>

#include "diagnostics/ErrorStorage.hpp"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs.h"

class SettingsStorage {
public:
    static constexpr uint8_t kDefaultVolumePercent = 50;

    explicit SettingsStorage(ErrorStorage& errors);
    ~SettingsStorage();

    SettingsStorage(const SettingsStorage&) = delete;
    SettingsStorage& operator=(const SettingsStorage&) = delete;

    esp_err_t Init();
    bool LoadVolume(uint8_t& percent);
    bool Start();
    bool RequestVolumeSave(uint8_t percent);
    TaskHandle_t GetTaskHandle() const;

private:
    static void TaskEntry(void* argument);
    void Run();
    void SaveVolume(uint8_t percent);

    ErrorStorage& errors_;
    nvs_handle_t handle_ = 0;
    QueueHandle_t queue_ = nullptr;
    TaskHandle_t taskHandle_ = nullptr;
};
