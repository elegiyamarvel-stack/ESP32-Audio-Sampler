
#include "InputManager.hpp"
#include "esp_log.h"

static const char* TAG = "InputManager";

InputManager::InputManager(
    const SampleManager& samples,
    AudioEngine& audio
)
    : samples_(samples), audio_(audio)
{
}

bool InputManager::HandlePadPress(uint8_t padId)
{
    const Sample* sample = samples_.GetSample(padId);

    if (!sample) {
        ESP_LOGW(TAG, "No sample for pad %u",
                 static_cast<unsigned>(padId));
        return false;
    }

    ESP_LOGI(TAG, "Pad %u pressed",
             static_cast<unsigned>(padId));

    return audio_.Play(*sample);
}
