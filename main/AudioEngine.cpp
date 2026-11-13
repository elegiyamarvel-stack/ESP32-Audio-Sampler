
#include "AudioEngine.hpp"
#include "esp_log.h"

static const char* TAG = "AudioEngine";

bool AudioEngine::Play(const Sample& sample)
{
    ESP_LOGI(TAG, "Playback requested: %s",
             sample.path.c_str());

    ESP_LOGW(TAG, "Hardware playback not implemented yet");
    return false;
}

void AudioEngine::Stop()
{
    ESP_LOGI(TAG, "Stop requested");
}
