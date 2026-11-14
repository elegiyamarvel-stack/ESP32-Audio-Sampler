
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <vector>

#include "AudioEngine.hpp"

class TestAudioOutput : public IAudioOutput {
public:
    WavInfo format{};
    std::vector<uint8_t> received;

    int writeCalls = 0;
    bool configured = false;
    bool stopped = false;
    bool failWrite = false;

    bool Configure(const WavInfo& info) override
    {
        format = info;
        configured = true;
        return true;
    }

    bool Write(const uint8_t* data, size_t size) override
    {
        ++writeCalls;

        if (failWrite) {
            return false;
        }

        received.insert(
            received.end(),
            data,
            data + size
        );

        return true;
    }

    void Stop() override
    {
        stopped = true;
    }
};

static void Write16(std::ofstream& out, uint16_t n)
{
    const char b[2] = {
        static_cast<char>(n & 0xFF),
        static_cast<char>((n >> 8) & 0xFF)
    };
    out.write(b, 2);
}

static void Write32(std::ofstream& out, uint32_t n)
{
    for (int i = 0; i < 4; ++i) {
        out.put(static_cast<char>((n >> (i * 8)) & 0xFF));
    }
}

static void CreateWav(const char* path)
{
    std::ofstream out(path, std::ios::binary);
    assert(out.is_open());

    constexpr uint32_t dataSize = 4100;

    out.write("RIFF", 4);
    Write32(out, 36 + dataSize);
    out.write("WAVE", 4);

    out.write("fmt ", 4);
    Write32(out, 16);
    Write16(out, 1);       // PCM
    Write16(out, 2);       // Stereo
    Write32(out, 44100);
    Write32(out, 44100 * 4);
    Write16(out, 4);
    Write16(out, 16);

    out.write("data", 4);
    Write32(out, dataSize);

    for (uint32_t i = 0; i < dataSize; ++i) {
        out.put(static_cast<char>(i & 0xFF));
    }

    out.close();
    assert(out.good());
}

static void TestPlayback()
{
    const char* path = "audio_engine_test.wav";
    CreateWav(path);

    TestAudioOutput output;
    AudioEngine engine(output);

    Sample sample{1, "Kick", path};

    assert(engine.Play(sample));
    assert(output.configured);
    assert(output.stopped);
    assert(output.format.sampleRate == 44100);
    assert(output.format.channels == 2);
    assert(output.received.size() == 4100);
    assert(output.writeCalls == 3);

    for (size_t i = 0; i < output.received.size(); ++i) {
        assert(output.received[i] ==
               static_cast<uint8_t>(i & 0xFF));
    }

    std::remove(path);
}

static void TestMissingFile()
{
    TestAudioOutput output;
    AudioEngine engine(output);

    Sample sample{
        1, "Missing", "missing_audio_file.wav"
    };

    assert(!engine.Play(sample));
    assert(!output.configured);
}

static void TestOutputFailure()
{
    const char* path = "audio_engine_test.wav";
    CreateWav(path);

    TestAudioOutput output;
    output.failWrite = true;

    AudioEngine engine(output);
    Sample sample{1, "Kick", path};

    assert(!engine.Play(sample));
    assert(output.stopped);

    std::remove(path);
}

int main()
{
    TestPlayback();
    TestMissingFile();
    TestOutputFailure();

    std::cout
        << "AudioEngine: all tests passed!\n";

    return 0;
}