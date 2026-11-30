
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <vector>

#include "DspAudioOutput.hpp"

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
    uint16_t raw =
        static_cast<uint16_t>(bytes[offset]) |
        (static_cast<uint16_t>(
            bytes[offset + 1]) << 8);

    int32_t value =
        raw >= 32768 ? static_cast<int32_t>(raw) - 65536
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
    DspAudioOutput dsp(capture);

    dsp.SetGain(0.5f);
    dsp.SetFilterEnabled(false);

    assert(dsp.Configure(MakeFormat()));

    // Left = 10000, Right = -10000
    const uint8_t pcm[] = {
        0x10, 0x27,
        0xF0, 0xD8
    };

    assert(dsp.Write(pcm, sizeof(pcm)));
    assert(capture.samples.size() == 4);

    assert(ReadSample(capture.samples, 0) == 5000);
    assert(ReadSample(capture.samples, 2) == -5000);

    dsp.Stop();
}

static void TestLimiter()
{
    CaptureOutput capture;
    DspAudioOutput dsp(capture);

    dsp.SetGain(2.0f);
    dsp.SetFilterEnabled(false);

    assert(dsp.Configure(MakeFormat()));

    const uint8_t pcm[] = {
        0xFF, 0x7F,  // 32767
        0x00, 0x80   // -32768
    };

    assert(dsp.Write(pcm, sizeof(pcm)));

    assert(ReadSample(capture.samples, 0) == 32767);
    assert(ReadSample(capture.samples, 2) == -32768);

    dsp.Stop();
}

static void TestLowPass()
{
    CaptureOutput capture;
    DspAudioOutput dsp(capture);

    dsp.SetGain(1.0f);
    dsp.SetFilterEnabled(true);

    assert(dsp.Configure(MakeFormat()));

    // Step input: both channels start at 10000.
    const uint8_t pcm[] = {
        0x10, 0x27,
        0x10, 0x27,
        0x10, 0x27,
        0x10, 0x27
    };

    assert(dsp.Write(pcm, sizeof(pcm)));

    const int16_t first =
        ReadSample(capture.samples, 0);

    const int16_t second =
        ReadSample(capture.samples, 4);

    // The low-pass filter smooths the step.
    assert(first > 0);
    assert(first < 10000);
    assert(second > first);
    assert(second < 10000);

    dsp.Stop();
}

static void TestSilence()
{
    CaptureOutput capture;
    DspAudioOutput dsp(capture);

    dsp.SetGain(2.0f);
    dsp.SetFilterEnabled(false);
    dsp.SetSilenced(true);

    assert(dsp.Configure(MakeFormat()));

    const uint8_t pcm[] = {
        0xFF, 0x7F,
        0x00, 0x80
    };

    assert(dsp.Write(pcm, sizeof(pcm)));
    assert(ReadSample(capture.samples, 0) == 0);
    assert(ReadSample(capture.samples, 2) == 0);

    dsp.Stop();
}

static void TestLargeBlockIsChunked()
{
    CaptureOutput capture;
    DspAudioOutput dsp(capture);
    dsp.SetGain(1.0f);
    dsp.SetFilterEnabled(false);

    assert(dsp.Configure(MakeFormat()));

    std::vector<uint8_t> pcm(8192, 0x00);
    assert(dsp.Write(pcm.data(), pcm.size()));
    assert(capture.samples == pcm);

    dsp.Stop();
}

int main()
{
    TestGain();
    TestLimiter();
    TestLowPass();
    TestSilence();
    TestLargeBlockIsChunked();

    std::cout
        << "All DSP tests passed!\n";

    return 0;
}
