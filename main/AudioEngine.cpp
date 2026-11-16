#include "AudioEngine.hpp"

#include <algorithm>
#include <array>
#include <climits>
#include <cstdint>
#include <cstdio>

namespace {
    constexpr size_t kBufferSize = 2048;
}

AudioEngine::AudioEngine(IAudioOutput& output)
    : output_(output)
{
}

bool AudioEngine::Play(const Sample& sample)
{

    stopRequested_.store(false);

    WavInfo info{};

    if (!wavReader_.ReadHeader(sample.path, info)) {
        return false;
    }

    if (info.dataOffset > LONG_MAX) {
        return false;
    }

    FILE* file = fopen(sample.path.c_str(), "rb");

    if (file == nullptr) {
        return false;
    }

    if (fseek(
            file,
            static_cast<long>(info.dataOffset),
            SEEK_SET) != 0) {

        fclose(file);
        return false;
    }

    if (!output_.Configure(info)) {
        fclose(file);
        return false;
    }

    std::array<uint8_t, kBufferSize> buffer{};

    uint32_t remaining = info.dataSize;
    bool success = true;

    while (remaining > 0) {

       
        if (stopRequested_.load()) {
            success = false;
            break;
        }

        
        const size_t requested = std::min(
            buffer.size(),
            static_cast<size_t>(remaining)
        );

        
        const size_t bytesRead = fread(
            buffer.data(),
            1,
            requested,
            file
        );

        
        if (bytesRead != requested) {
            success = false;
            break;
        }

        
        if (!output_.Write(buffer.data(), bytesRead)) {
            success = false;
            break;
        }

        
        remaining -= static_cast<uint32_t>(bytesRead);
    }

   
    output_.Stop();

    
    fclose(file);

    
    return success &&
           remaining == 0 &&
           !stopRequested_.load();
}


void AudioEngine::Stop()
{
    stopRequested_.store(true);
}
