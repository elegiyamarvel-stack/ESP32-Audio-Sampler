#include "audio/WavReader.hpp"

#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstring>
#include <limits>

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
    return static_cast<bool>(
        ReadHeaderDetailed(path, info));
}

WavReadResult WavReader::ReadHeaderDetailed(
    const std::string& path,
    WavInfo& info) const
{
    info = {};

    FILE* file = fopen(path.c_str(), "rb");

    if (!file) {
        return {
            WavReadError::OpenFailed,
            errno
        };
    }

    WavReadResult result{
        WavReadError::InvalidContainer,
        0
    };
    char id[4];
    uint32_t riffSize = 0;
    bool hasFormat = false;
    bool hasData = false;
    uint16_t audioFormat = 0;
    uint32_t byteRate = 0;
    uint16_t blockAlign = 0;

    do {
        if (fread(id, 1, 4, file) != 4 ||
            memcmp(id, "RIFF", 4) != 0 ||
            !ReadU32(file, riffSize) ||
            fread(id, 1, 4, file) != 4 ||
            memcmp(id, "WAVE", 4) != 0) {
            break;
        }

        result.error = WavReadError::IoError;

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

                if (!ReadU32(file, byteRate) ||
                    !ReadU16(file, blockAlign) ||
                    !ReadU16(file, info.bitsPerSample)) {
                    break;
                }

                hasFormat = true;
            }

            if (memcmp(id, "data", 4) == 0) {
                if (static_cast<unsigned long>(
                        chunkStart) >
                    std::numeric_limits<uint32_t>::max()) {
                    result.error =
                        WavReadError::OffsetOutOfRange;
                    break;
                }

                info.dataOffset =
                    static_cast<uint32_t>(chunkStart);
                info.dataSize = chunkSize;
                hasData = true;
            }

            if (hasFormat && hasData) {
                break;
            }

            // WAV chunks are aligned to two bytes.
            const uint32_t padding =
                chunkSize & 1U;

            const uint64_t nextOffset =
                static_cast<uint64_t>(chunkStart) +
                chunkSize +
                padding;

            if (nextOffset >
                static_cast<uint64_t>(LONG_MAX)) {
                result.error =
                    WavReadError::OffsetOutOfRange;
                break;
            }

            const long next =
                static_cast<long>(nextOffset);

            if (fseek(file, next, SEEK_SET) != 0) {
                break;
            }
        }

        if (result.error ==
            WavReadError::OffsetOutOfRange) {
            break;
        }

        if (!hasFormat) {
            result.error = WavReadError::MissingFormat;
            break;
        }

        if (!hasData) {
            result.error = WavReadError::MissingData;
            break;
        }

        if (audioFormat != 1) {
            result.error =
                WavReadError::UnsupportedEncoding;
            break;
        }

        if (info.channels != 1 &&
            info.channels != 2) {
            result.error =
                WavReadError::UnsupportedChannels;
            break;
        }

        if (info.sampleRate != 44100 &&
            info.sampleRate != 48000) {
            result.error =
                WavReadError::UnsupportedSampleRate;
            break;
        }

        if (info.bitsPerSample != 16) {
            result.error =
                WavReadError::UnsupportedBitsPerSample;
            break;
        }

        const uint32_t expectedBlockAlign =
            static_cast<uint32_t>(info.channels) *
            (info.bitsPerSample / 8U);

        if (expectedBlockAlign == 0 ||
            blockAlign != expectedBlockAlign ||
            byteRate !=
                info.sampleRate * expectedBlockAlign) {
            result.error =
                WavReadError::InvalidBlockAlign;
            break;
        }

        if (info.dataSize == 0 ||
            info.dataSize % blockAlign != 0) {
            result.error =
                WavReadError::InvalidDataSize;
            break;
        }

        result = {};

    } while (false);

    fclose(file);
    return result;
}
