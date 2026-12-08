
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>

#include "audio/WavReader.hpp"

static void Write16(std::ofstream& out, uint16_t value)
{
    char bytes[2] = {
        static_cast<char>(value & 0xFF),
        static_cast<char>((value >> 8) & 0xFF)
    };

    out.write(bytes, 2);
}

static void Write32(std::ofstream& out, uint32_t value)
{
    char bytes[4] = {
        static_cast<char>(value & 0xFF),
        static_cast<char>((value >> 8) & 0xFF),
        static_cast<char>((value >> 16) & 0xFF),
        static_cast<char>((value >> 24) & 0xFF)
    };

    out.write(bytes, 4);
}

static void CreateTestWav(
    const std::string& path,
    uint32_t rate,
    uint16_t format = 1,
    uint16_t channels = 2
)
{
    std::ofstream out(path, std::ios::binary);
    assert(out.is_open());

    // RIFF header
    out.write("RIFF", 4);
    const uint16_t blockAlign =
        static_cast<uint16_t>(channels * 2U);
    Write32(out, 36U + blockAlign);
    out.write("WAVE", 4);

    // PCM format chunk
    out.write("fmt ", 4);
    Write32(out, 16);
    Write16(out, format);
    Write16(out, channels);
    Write32(out, rate);
    Write32(out, rate * blockAlign);
    Write16(out, blockAlign);
    Write16(out, 16);

    // One PCM frame
    out.write("data", 4);
    Write32(out, blockAlign);
    const char samples[4] = {0, 0, 0, 0};
    out.write(samples, blockAlign);

    out.close();
    assert(out.good());
}

void TestWav44100()
{
    const std::string path = "test_44100.wav";
    CreateTestWav(path, 44100);

    WavReader reader;
    WavInfo info{};

    assert(reader.ReadHeader(path, info));
    assert(info.channels == 2);
    assert(info.sampleRate == 44100);
    assert(info.bitsPerSample == 16);
    assert(info.dataSize == 4);
    assert(info.dataOffset == 44);

    std::remove(path.c_str());
}

void TestWav48000()
{
    const std::string path = "test_48000.wav";
    CreateTestWav(path, 48000);

    WavReader reader;
    WavInfo info{};

    assert(reader.ReadHeader(path, info));
    assert(info.sampleRate == 48000);

    std::remove(path.c_str());
}

void TestUnsupportedFormat()
{
    const std::string path = "test_float.wav";

    // Format 3 is IEEE floating-point, not PCM.
    CreateTestWav(path, 44100, 3);

    WavReader reader;
    WavInfo info{};

    assert(!reader.ReadHeader(path, info));

    std::remove(path.c_str());
}

void TestUnsupportedRate()
{
    const std::string path = "test_22050.wav";
    CreateTestWav(path, 22050);

    WavReader reader;
    WavInfo info{};

    assert(!reader.ReadHeader(path, info));

    std::remove(path.c_str());
}

void TestInvalidHeader()
{
    const std::string path = "test_invalid.wav";

    {
        std::ofstream out(path, std::ios::binary);
        out.write("INVALID", 7);
    }

    WavReader reader;
    WavInfo info{};

    assert(!reader.ReadHeader(path, info));

    std::remove(path.c_str());
}

void TestMissingFile()
{
    WavReader reader;
    WavInfo info{};

    assert(!reader.ReadHeader(
        "file_that_does_not_exist.wav", info
    ));

    const WavReadResult result =
        reader.ReadHeaderDetailed(
            "file_that_does_not_exist.wav",
            info);
    assert(result.error == WavReadError::OpenFailed);
}

void TestDetailedErrorsAndMonoParsing()
{
    const std::string floatPath =
        "test_detailed_float.wav";
    CreateTestWav(floatPath, 44100, 3);

    WavReader reader;
    WavInfo info{};
    const WavReadResult floatResult =
        reader.ReadHeaderDetailed(floatPath, info);
    assert(floatResult.error ==
        WavReadError::UnsupportedEncoding);
    std::remove(floatPath.c_str());

    const std::string monoPath = "test_mono.wav";
    CreateTestWav(monoPath, 44100, 1, 1);
    const WavReadResult monoResult =
        reader.ReadHeaderDetailed(monoPath, info);
    assert(monoResult);
    assert(info.channels == 1);
    assert(info.dataSize == 2);
    std::remove(monoPath.c_str());
}

int main()
{
    TestWav44100();
    TestWav48000();
    TestUnsupportedFormat();
    TestUnsupportedRate();
    TestInvalidHeader();
    TestMissingFile();
    TestDetailedErrorsAndMonoParsing();

    std::cout << "WavReader: all tests passed!\n";
    return 0;
}
