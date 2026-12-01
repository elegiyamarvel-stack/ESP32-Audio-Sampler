#pragma once

#include <cstdint>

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
    uint8_t padId = 0;
};
