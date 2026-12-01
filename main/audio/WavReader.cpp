#include "audio/WavReader.hpp"

#include <cstdio>
#include <cstring>

namespace {

bool ReadU16(FILE* file, uint16_t& value)
{
    unsigned char b[2];

    if (fread(b, 1, 2, file) != 2) {
        return false;
    }

    value = static_cast<uint16_t>(
        b[0] | (b[1] << 8)
    );

    return true;
}

bool ReadU32(FILE* file, uint32_t& value)
{
    unsigned char b[4];

    if (fread(b, 1, 4, file) != 4) {
        return false;
    }

    value = static_cast<uint32_t>(
        b[0] |
        (b[1] << 8) |
        (b[2] << 16) |
        (b[3] << 24)
    );

    return true;
}

} // namespace

bool WavReader::ReadHeader(
    const std::string& path,
    WavInfo& info
) const
{
    info = {};

    FILE* file = fopen(path.c_str(), "rb");

    if (!file) {
        return false;
    }

    bool valid = false;
    char id[4];
    uint32_t riffSize = 0;

    do {
        if (fread(id, 1, 4, file) != 4 ||
            memcmp(id, "RIFF", 4) != 0 ||
            !ReadU32(file, riffSize) ||
            fread(id, 1, 4, file) != 4 ||
            memcmp(id, "WAVE", 4) != 0) {
            break;
        }

        bool hasFormat = false;
        bool hasData = false;
        uint16_t audioFormat = 0;

        while (true) {
            if (fread(id, 1, 4, file) != 4) {
                break;
            }

            uint32_t chunkSize = 0;

            if (!ReadU32(file, chunkSize)) {
                break;
            }

            long chunkStart = ftell(file);

            if (chunkStart < 0) {
                break;
            }

            if (memcmp(id, "fmt ", 4) == 0) {
                if (chunkSize < 16 ||
                    !ReadU16(file, audioFormat) ||
                    !ReadU16(file, info.channels) ||
                    !ReadU32(file, info.sampleRate)) {
                    break;
                }

                uint32_t byteRate = 0;
                uint16_t blockAlign = 0;

                if (!ReadU32(file, byteRate) ||
                    !ReadU16(file, blockAlign) ||
                    !ReadU16(file, info.bitsPerSample)) {
                    break;
                }

                hasFormat = true;
            }

            if (memcmp(id, "data", 4) == 0) {
                info.dataOffset =
                    static_cast<uint32_t>(chunkStart);
                info.dataSize = chunkSize;
                hasData = true;
            }

            if (hasFormat && hasData) {
                valid = true;
                break;
            }

            // WAV chunks are aligned to two bytes.
            long next = chunkStart + chunkSize +
                        (chunkSize & 1U);

            if (fseek(file, next, SEEK_SET) != 0) {
                break;
            }
        }

        valid = valid &&
                audioFormat == 1 &&
                (info.channels == 1 || info.channels == 2) &&
                (info.sampleRate == 44100 ||
                 info.sampleRate == 48000) &&
                info.bitsPerSample == 16 &&
                info.dataSize > 0;

    } while (false);

    fclose(file);
    return valid;
}
