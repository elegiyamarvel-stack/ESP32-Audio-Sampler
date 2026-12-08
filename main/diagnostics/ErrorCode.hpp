#pragma once

#include <cstdint>

enum class ErrorDomain : uint8_t {
    Application,
    Storage,
    Audio,
    Codec,
    I2s,
    I2c,
    Input,
    Display,
    FreeRtos
};

enum class ErrorSeverity : uint8_t {
    Info,
    Warning,
    Recoverable,
    Fatal
};

enum class ErrorCode : uint16_t {
    None,

    QueueCreateFailed,
    MutexCreateFailed,
    TaskCreateFailed,
    ApplicationInitFailed,
    TaskWatchdogFailed,
    LowTaskStack,
    LowHeap,
    UnexpectedReset,
    SettingsInitFailed,
    SettingsReadFailed,
    SettingsWriteFailed,

    SdMountFailed,
    SdReadFailed,
    SampleMissing,
    InvalidWav,
    UnsupportedAudioFormat,

    I2cBusInitFailed,
    I2cLockTimeout,
    I2cTransferFailed,

    CodecInitFailed,
    CodecUpdateFailed,

    I2sInitFailed,
    I2sConfigureFailed,
    I2sWriteFailed,
    I2sStopFailed,

    InputInitFailed,
    InputScanFailed,
    CommandQueueFull,

    DisplayInitFailed,
    DisplayUpdateFailed
};
