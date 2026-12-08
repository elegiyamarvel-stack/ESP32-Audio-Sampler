#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <vector>

#include "audio/PitchControl.hpp"
#include "audio/PlaybackRateAudioOutput.hpp"
#include "audio/VolumeControl.hpp"

class CaptureRateOutput : public IAudioOutput {
public:
    std::vector<uint8_t> bytes;
    int configureCalls = 0;
    int finishCalls = 0;
    int stopCalls = 0;

    bool Configure(const WavInfo&) override
    {
        ++configureCalls;
        return true;
    }

    bool Write(
        const uint8_t* data,
        size_t size) override
    {
        bytes.insert(bytes.end(), data, data + size);
        return true;
    }

    void Finish() override
    {
        ++finishCalls;
    }

    void Stop() override
    {
        ++stopCalls;
    }
};

static WavInfo MakeFormat()
{
    WavInfo info{};
    info.channels = 2;
    info.sampleRate = 44100;
    info.bitsPerSample = 16;
    return info;
}

static void Append16(
    std::vector<uint8_t>& bytes,
    int16_t value)
{
    const uint16_t raw = static_cast<uint16_t>(value);
    bytes.push_back(
        static_cast<uint8_t>(raw & 0xFFU));
    bytes.push_back(
        static_cast<uint8_t>(raw >> 8U));
}

static std::vector<uint8_t> MakeRamp(size_t frames)
{
    std::vector<uint8_t> bytes;
    bytes.reserve(frames * 4U);

    for (size_t i = 0; i < frames; ++i) {
        const int16_t left =
            static_cast<int16_t>(i * 100);
        const int16_t right =
            static_cast<int16_t>(-left);
        Append16(bytes, left);
        Append16(bytes, right);
    }

    return bytes;
}

static size_t FrameCount(
    const CaptureRateOutput& capture)
{
    assert(capture.bytes.size() % 4U == 0);
    return capture.bytes.size() / 4U;
}

static void TestZeroPitchAndBlockBoundary()
{
    const auto source = MakeRamp(32);
    CaptureRateOutput capture;
    PlaybackRateAudioOutput pitch(capture);

    pitch.SetSemitones(0);
    assert(pitch.Configure(MakeFormat()));
    assert(pitch.Write(source.data(), 9U * 4U));
    assert(pitch.Write(
        source.data() + 9U * 4U,
        source.size() - 9U * 4U));
    pitch.Finish();

    assert(capture.bytes == source);
    assert(capture.finishCalls == 1);
}

static void TestOctavesAndIntermediatePitch()
{
    const auto source = MakeRamp(64);

    CaptureRateOutput highCapture;
    PlaybackRateAudioOutput high(highCapture);
    high.SetSemitones(12);
    assert(std::fabs(high.GetRate() - 2.0f) < 0.0001f);
    assert(high.Configure(MakeFormat()));
    assert(high.Write(source.data(), source.size()));
    high.Finish();
    assert(FrameCount(highCapture) == 32);
    assert(high.GetOutputPositionMs() ==
        FrameCount(highCapture) * 1000U / 44100U);

    CaptureRateOutput lowCapture;
    PlaybackRateAudioOutput low(lowCapture);
    low.SetSemitones(-12);
    assert(std::fabs(low.GetRate() - 0.5f) < 0.0001f);
    assert(low.Configure(MakeFormat()));
    assert(low.Write(source.data(), source.size()));
    low.Finish();
    assert(FrameCount(lowCapture) == 128);
    assert(low.GetOutputPositionMs() ==
        FrameCount(lowCapture) * 1000U / 44100U);

    CaptureRateOutput middleCapture;
    PlaybackRateAudioOutput middle(middleCapture);
    middle.SetSemitones(7);
    const float expected =
        std::pow(2.0f, 7.0f / 12.0f);
    assert(std::fabs(
        middle.GetRate() - expected) < 0.0001f);
    assert(middle.Configure(MakeFormat()));
    assert(middle.Write(source.data(), source.size()));
    middle.Finish();

    const size_t expectedFrames =
        static_cast<size_t>(std::ceil(
            64.0 / static_cast<double>(expected)));
    assert(FrameCount(middleCapture) == expectedFrames);
}

static void TestFractionalPhaseAcrossBlocks()
{
    const auto source = MakeRamp(80);

    CaptureRateOutput singleCapture;
    PlaybackRateAudioOutput single(singleCapture);
    single.SetSemitones(5);
    assert(single.Configure(MakeFormat()));
    assert(single.Write(source.data(), source.size()));
    single.Finish();

    CaptureRateOutput splitCapture;
    PlaybackRateAudioOutput split(splitCapture);
    split.SetSemitones(5);
    assert(split.Configure(MakeFormat()));

    constexpr size_t firstFrames = 17;
    assert(split.Write(
        source.data(), firstFrames * 4U));
    assert(split.Write(
        source.data() + firstFrames * 4U,
        source.size() - firstFrames * 4U));
    split.Finish();

    assert(splitCapture.bytes == singleCapture.bytes);
}

static void TestChangeDuringPlayback()
{
    const auto source = MakeRamp(512);
    CaptureRateOutput capture;
    PlaybackRateAudioOutput pitch(capture);

    assert(pitch.Configure(MakeFormat()));
    assert(pitch.Write(source.data(), source.size()));

    pitch.SetSemitones(12);
    assert(pitch.GetSemitones() == 12);
    assert(pitch.Write(source.data(), source.size()));
    pitch.Finish();

    const size_t frames = FrameCount(capture);
    assert(frames > 512);
    assert(frames < 1024);
}

static void TestStopResumeAndPitchPersistence()
{
    const auto source = MakeRamp(16);
    CaptureRateOutput capture;
    PlaybackRateAudioOutput pitch(capture);

    pitch.SetSemitones(-7);
    assert(pitch.Configure(MakeFormat()));
    assert(pitch.Write(source.data(), source.size()));
    const uint32_t positionBeforePause =
        pitch.GetOutputPositionMs();
    pitch.Stop();
    assert(capture.stopCalls == 1);
    assert(pitch.GetOutputPositionMs() ==
        positionBeforePause);
    assert(pitch.GetSemitones() == -7);

    capture.bytes.clear();
    pitch.PreservePositionOnNextConfigure();
    assert(pitch.Configure(MakeFormat()));
    assert(pitch.GetOutputPositionMs() ==
        positionBeforePause);
    assert(pitch.Write(source.data(), source.size()));
    pitch.Finish();
    assert(pitch.GetSemitones() == -7);
    assert(capture.finishCalls == 1);
}

static void TestPitchLimitsResetAndIndependence()
{
    PitchControl pitch;
    VolumeControl volume(65);

    for (int i = 0; i < 30; ++i) {
        pitch.Increase();
    }
    assert(pitch.GetSemitones() == 12);
    assert(!pitch.Increase());
    assert(volume.GetPercent() == 65);

    for (int i = 0; i < 30; ++i) {
        pitch.Decrease();
    }
    assert(pitch.GetSemitones() == -12);
    assert(!pitch.Decrease());
    assert(volume.GetPercent() == 65);

    assert(pitch.Reset());
    assert(pitch.GetSemitones() == 0);
    assert(!pitch.Reset());

    volume.Increase();
    assert(volume.GetPercent() == 70);
    assert(pitch.GetSemitones() == 0);
}

int main()
{
    TestZeroPitchAndBlockBoundary();
    TestOctavesAndIntermediatePitch();
    TestFractionalPhaseAcrossBlocks();
    TestChangeDuringPlayback();
    TestStopResumeAndPitchPersistence();
    TestPitchLimitsResetAndIndependence();

    std::cout
        << "All playback-rate tests passed!\n";
    return 0;
}
