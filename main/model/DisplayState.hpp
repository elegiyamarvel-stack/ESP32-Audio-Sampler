#pragma once

#include <cstdint>

#include "model/PlaybackState.hpp"
#include "model/SystemState.hpp"
#include "diagnostics/ErrorCode.hpp"

struct DisplayState {
    uint8_t padId = 0;
    char sampleName[12] = {};
    PlaybackState playback = PlaybackState::Stopped;
    uint32_t positionMs = 0;
    uint32_t durationMs = 0;
    uint8_t volumePercent = 0;
    bool muted = false;
    int8_t pitchSemitones = 0;
    SystemState systemState = SystemState::Starting;
    ErrorCode activeError = ErrorCode::None;
    uint8_t activeErrorCount = 0;
};
