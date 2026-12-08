
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <vector>

#include "audio/AudioEngine.hpp"

class TestAudioOutput : public IAudioOutput {
public:
    WavInfo format{};
    std::vector<uint8_t> received;

    int writeCalls = 0;
    int configureCalls = 0;
    int stopCalls = 0;
    bool configured = false;
    bool stopped = false;
    bool failConfigure = false;
    bool failWrite = false;

    bool Configure(const WavInfo& info) override
    {
        format = info;
        ++configureCalls;

        if (failConfigure) {
            return false;
        }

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
        ++stopCalls;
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

static void CreateWav(
    const char* path,
    uint32_t declaredDataSize = 4100,
    uint32_t actualDataSize = 4100,
    uint8_t seed = 0)
{
    std::ofstream out(path, std::ios::binary);
    assert(out.is_open());

    out.write("RIFF", 4);
    Write32(out, 36 + declaredDataSize);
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
    Write32(out, declaredDataSize);

    for (uint32_t i = 0; i < actualDataSize; ++i) {
        out.put(static_cast<char>((i + seed) & 0xFF));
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
    assert(engine.GetLastError() ==
        AudioEngineError::WavOpenFailed);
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
    assert(engine.GetLastError() ==
        AudioEngineError::OutputWriteFailed);

    std::remove(path);
}

static void TestOutputConfigureFailure()
{
    const char* path =
        "audio_engine_configure_failure.wav";
    CreateWav(path);

    TestAudioOutput output;
    output.failConfigure = true;

    AudioEngine engine(output);
    Sample sample{1, "Kick", path};

    assert(!engine.Start(sample));
    assert(engine.GetLastError() ==
        AudioEngineError::OutputConfigureFailed);

    std::remove(path);
}

static void ProcessToEnd(AudioEngine& engine)
{
    while (engine.GetState() == PlaybackState::Playing) {
        const auto result = engine.ProcessBlock();
        assert(result != PlaybackStepResult::Error);
    }
}

static void TestPauseResume()
{
    const char* path = "audio_engine_pause.wav";
    CreateWav(path);

    TestAudioOutput output;
    AudioEngine engine(output);
    Sample sample{1, "Kick", path};

    assert(engine.Start(sample));
    assert(engine.GetState() == PlaybackState::Playing);
    assert(engine.ProcessBlock() ==
           PlaybackStepResult::Playing);
    assert(engine.GetPositionBytes() == 2048);

    assert(engine.Pause());
    assert(engine.GetState() == PlaybackState::Paused);
    assert(engine.GetPositionBytes() == 2048);
    assert(engine.ProcessBlock() ==
           PlaybackStepResult::Idle);

    assert(engine.Resume());
    assert(output.configureCalls == 2);
    ProcessToEnd(engine);

    assert(engine.GetState() == PlaybackState::Stopped);
    assert(engine.GetPositionBytes() == 4100);
    assert(output.received.size() == 4100);

    std::remove(path);
}

static void TestStopFromPlaying()
{
    const char* path = "audio_engine_stop.wav";
    CreateWav(path);

    TestAudioOutput output;
    AudioEngine engine(output);
    Sample sample{1, "Kick", path};

    assert(engine.Start(sample));
    engine.ProcessBlock();
    engine.Stop();

    assert(engine.GetState() == PlaybackState::Stopped);
    assert(engine.GetPositionBytes() == 0);
    assert(engine.ProcessBlock() ==
           PlaybackStepResult::Idle);

    std::remove(path);
}

static void TestStopFromPaused()
{
    const char* path = "audio_engine_stop_paused.wav";
    CreateWav(path);

    TestAudioOutput output;
    AudioEngine engine(output);
    Sample sample{1, "Kick", path};

    assert(engine.Start(sample));
    engine.ProcessBlock();
    assert(engine.Pause());
    engine.Stop();

    assert(engine.GetState() == PlaybackState::Stopped);
    assert(engine.GetPositionBytes() == 0);

    std::remove(path);
}

static void TestRestartFromEveryState()
{
    const char* path = "audio_engine_restart.wav";
    CreateWav(path);

    TestAudioOutput output;
    AudioEngine engine(output);
    Sample sample{1, "Kick", path};

    assert(engine.Start(sample));
    engine.ProcessBlock();
    assert(engine.Restart());
    assert(engine.GetPositionBytes() == 0);
    assert(engine.GetState() == PlaybackState::Playing);

    engine.ProcessBlock();
    assert(engine.Pause());
    assert(engine.Restart());
    assert(engine.GetPositionBytes() == 0);
    assert(engine.GetState() == PlaybackState::Playing);

    engine.Stop();
    assert(engine.Restart());
    assert(engine.GetPositionBytes() == 0);
    assert(engine.GetState() == PlaybackState::Playing);

    engine.Stop();
    std::remove(path);
}

static void TestSelectAndRepeat()
{
    const char* firstPath = "audio_engine_first.wav";
    const char* secondPath = "audio_engine_second.wav";
    CreateWav(firstPath, 4100, 4100, 0);
    CreateWav(secondPath, 4100, 4100, 17);

    TestAudioOutput output;
    AudioEngine engine(output);
    Sample first{1, "First", firstPath};
    Sample second{2, "Second", secondPath};

    assert(engine.Start(first));
    engine.ProcessBlock();
    assert(engine.Start(second));
    assert(engine.GetPositionBytes() == 0);
    assert(engine.GetState() == PlaybackState::Playing);

    engine.ProcessBlock();
    assert(engine.Start(second));
    assert(engine.GetPositionBytes() == 0);

    engine.Stop();
    std::remove(firstPath);
    std::remove(secondPath);
}

static void TestNaturalCompletion()
{
    const char* path = "audio_engine_complete.wav";
    CreateWav(path);

    TestAudioOutput output;
    AudioEngine engine(output);
    Sample sample{1, "Kick", path};

    assert(engine.Start(sample));
    ProcessToEnd(engine);

    assert(engine.GetState() == PlaybackState::Stopped);
    assert(engine.GetPositionBytes() ==
           engine.GetDurationBytes());
    assert(output.stopCalls == 1);

    std::remove(path);
}

static void TestReadFailure()
{
    const char* path = "audio_engine_truncated.wav";
    CreateWav(path, 4100, 2048);

    TestAudioOutput output;
    AudioEngine engine(output);
    Sample sample{1, "Broken", path};

    assert(engine.Start(sample));
    assert(engine.ProcessBlock() ==
           PlaybackStepResult::Playing);
    assert(engine.ProcessBlock() ==
           PlaybackStepResult::Error);
    assert(engine.GetState() == PlaybackState::Stopped);
    assert(engine.GetLastError() ==
        AudioEngineError::FileReadFailed);

    std::remove(path);
}

static void TestRapidCommandsAndNoRestartAfterStop()
{
    const char* path = "audio_engine_rapid.wav";
    CreateWav(path);

    TestAudioOutput output;
    AudioEngine engine(output);
    Sample sample{1, "Kick", path};

    assert(!engine.Restart());
    assert(!engine.Pause());
    assert(engine.Start(sample));
    assert(engine.Pause());
    assert(engine.Resume());
    assert(engine.Restart());
    engine.Stop();

    const int writesAfterStop = output.writeCalls;

    for (int i = 0; i < 4; ++i) {
        assert(engine.ProcessBlock() ==
               PlaybackStepResult::Idle);
    }

    assert(engine.GetState() == PlaybackState::Stopped);
    assert(output.writeCalls == writesAfterStop);

    std::remove(path);
}

static void TestRequestedStop()
{
    const char* path = "audio_engine_requested_stop.wav";
    CreateWav(path);

    TestAudioOutput output;
    AudioEngine engine(output);
    Sample sample{1, "Kick", path};

    assert(engine.Start(sample));
    engine.ProcessBlock();
    engine.RequestStop();

    assert(engine.ProcessBlock() ==
           PlaybackStepResult::Stopped);
    assert(engine.GetState() == PlaybackState::Stopped);
    assert(engine.GetPositionBytes() == 0);

    std::remove(path);
}

int main()
{
    TestPlayback();
    TestMissingFile();
    TestOutputFailure();
    TestOutputConfigureFailure();
    TestPauseResume();
    TestStopFromPlaying();
    TestStopFromPaused();
    TestRestartFromEveryState();
    TestSelectAndRepeat();
    TestNaturalCompletion();
    TestReadFailure();
    TestRapidCommandsAndNoRestartAfterStop();
    TestRequestedStop();

    std::cout
        << "AudioEngine: all tests passed!\n";

    return 0;
}
