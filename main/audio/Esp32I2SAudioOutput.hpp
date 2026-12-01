
#pragma once

#include <cstdint>
#include <cstddef>

#include "audio/IAudioOutput.hpp"
#include "audio/ES8388Codec.hpp"

#include "esp_err.h"
#include "driver/i2s_std.h"

class Esp32I2SAudioOutput : public IAudioOutput {
public:
    explicit Esp32I2SAudioOutput(ES8388Codec& codec);

    esp_err_t Init();

    bool Configure(const WavInfo& info) override;

    bool Write(
        const uint8_t* data,
        size_t size
    ) override;

    void Finish() override;
    void Stop() override;

private:
    ES8388Codec& codec_;

    i2s_chan_handle_t tx_ = nullptr;

    uint32_t sampleRate_ = 44100;
    size_t dmaBufferSize_ = 0;
    bool enabled_ = false;
};
