
#include "esp_log.h"

#include "SampleManager.hpp"
#include "WavReader.hpp"
#include "AudioEngine.hpp"
#include "InputManager.hpp"

static const char* TAG = "AudioSampler";

extern "C" void app_main(void)
{
    ESP_LOGI(TAG, "Audio Sampler started");

    SampleManager sampleManager;
    AudioEngine audioEngine;
    InputManager inputManager(sampleManager, audioEngine);

    // Assign WAV files to pads.
    sampleManager.AssignSample(
        {1, "Kick", "/sdcard/pad1.wav.wav"}
    );

    sampleManager.AssignSample(
        {2, "Snare", "/sdcard/pad2.wav.wav"}
    );

    sampleManager.AssignSample(
        {3, "HiHat", "/sdcard/pad3.wav.wav"}
    );

    sampleManager.AssignSample(
        {4, "Clap", "/sdcard/pad4.wav.wav"}
    );

    sampleManager.AssignSample(
        {5, "Loop", "/sdcard/pad5.wav.wav"}
    );

    // Test the pad assignment logic.
    for (uint8_t pad = 1; pad <= 6; ++pad) {
        const Sample* sample = sampleManager.GetSample(pad);

        if (sample) {
            ESP_LOGI(TAG, "Pad %u -> %s",
                     static_cast<unsigned>(pad),
                     sample->name.c_str());
        } else {
            ESP_LOGI(TAG, "Pad %u -> empty",
                     static_cast<unsigned>(pad));
        }
    }

    // Simulate one button press.
    inputManager.HandlePadPress(1);

    ESP_LOGI(TAG, "Software initialization complete");
}
