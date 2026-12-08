#pragma once

#include <cstdint>
#include <string>

struct WavInfo {
    uint16_t channels = 0;
    uint32_t sampleRate = 0;
    uint16_t bitsPerSample = 0;
    uint32_t dataSize = 0;
    uint32_t dataOffset = 0;
};

enum class WavReadError : uint8_t {
    None,
    OpenFailed,
    InvalidContainer,
    IoError,
    MissingFormat,
    MissingData,
    UnsupportedEncoding,
    UnsupportedChannels,
    UnsupportedSampleRate,
    UnsupportedBitsPerSample,
    InvalidBlockAlign,
    InvalidDataSize,
    OffsetOutOfRange
};

struct WavReadResult {
    WavReadError error = WavReadError::None;
    int nativeCode = 0;

    explicit operator bool() const {
        return error == WavReadError::None;
    }
};

class WavReader {
public:
    bool ReadHeader(const std::string& path, WavInfo& info) const;
    WavReadResult ReadHeaderDetailed(
        const std::string& path,
        WavInfo& info) const;
};
