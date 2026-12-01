#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <vector>

#include "audio/PcmGainAudioOutput.hpp"

class CaptureOutput : public IAudioOutput {
public:
    std::vector<uint8_t> samples;

    bool Configure(const WavInfo&) override
    {
        return true;
    }

    bool Write(
        const uint8_t* data,
        size_t size) override
    {
        samples.insert(
            samples.end(), data, data + size);
        return true;
    }

    void Stop() override {}
};

static int16_t ReadSample(
    const std::vector<uint8_t>& bytes,
    size_t offset)
{
    const uint16_t raw =
        static_cast<uint16_t>(bytes[offset]) |
        (static_cast<uint16_t>(
            bytes[offset + 1]) << 8U);

    const int32_t value =
        raw >= 32768
            ? static_cast<int32_t>(raw) - 65536
            : static_cast<int32_t>(raw);

    return static_cast<int16_t>(value);
}

static WavInfo MakeFormat()
{
    WavInfo info{};
    info.channels = 2;
    info.sampleRate = 44100;
    info.bitsPerSample = 16;
    return info;
}

static void TestGain()
{
    CaptureOutput capture;
    PcmGainAudioOutput pcmGain(capture);
    pcmGain.SetGain(0.5f);

    assert(pcmGain.Configure(MakeFormat()));

    const uint8_t pcm[] = {
        0x10, 0x27,
        0xF0, 0xD8
    };

    assert(pcmGain.Write(pcm, sizeof(pcm)));
    assert(capture.samples.size() == 4);
    assert(ReadSample(capture.samples, 0) == 5000);
    assert(ReadSample(capture.samples, 2) == -5000);

    pcmGain.Stop();
}

static void TestLimiter()
{
    CaptureOutput capture;
    PcmGainAudioOutput pcmGain(capture);
    pcmGain.SetGain(2.0f);

    assert(pcmGain.Configure(MakeFormat()));

    const uint8_t pcm[] = {
        0xFF, 0x7F,
        0x00, 0x80
    };

    assert(pcmGain.Write(pcm, sizeof(pcm)));
    assert(ReadSample(capture.samples, 0) == 32767);
    assert(ReadSample(capture.samples, 2) == -32768);

    pcmGain.Stop();
}

static void TestSilence()
{
    CaptureOutput capture;
    PcmGainAudioOutput pcmGain(capture);
    pcmGain.SetGain(2.0f);
    pcmGain.SetSilenced(true);

    assert(pcmGain.Configure(MakeFormat()));

    const uint8_t pcm[] = {
        0xFF, 0x7F,
        0x00, 0x80
    };

    assert(pcmGain.Write(pcm, sizeof(pcm)));
    assert(ReadSample(capture.samples, 0) == 0);
    assert(ReadSample(capture.samples, 2) == 0);

    pcmGain.Stop();
}

static void TestLargeBlockIsChunked()
{
    CaptureOutput capture;
    PcmGainAudioOutput pcmGain(capture);
    pcmGain.SetGain(1.0f);

    assert(pcmGain.Configure(MakeFormat()));

    std::vector<uint8_t> pcm(8192, 0x00);
    assert(pcmGain.Write(pcm.data(), pcm.size()));
    assert(capture.samples == pcm);

    pcmGain.Stop();
}

int main()
{
    TestGain();
    TestLimiter();
    TestSilence();
    TestLargeBlockIsChunked();

    std::cout
        << "All PCM gain tests passed!\n";
    return 0;
}
