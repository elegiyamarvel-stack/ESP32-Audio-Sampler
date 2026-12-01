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

class WavReader {
public:
    bool ReadHeader(const std::string& path, WavInfo& info) const;
};
