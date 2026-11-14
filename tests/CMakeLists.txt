
cmake_minimum_required(VERSION 3.16)

project(AudioSamplerTests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

enable_testing()

# Keep assert enabled in Release builds
add_compile_options(
    $<$<CXX_COMPILER_ID:MSVC>:/UNDEBUG>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>
)

# SampleManager tests
add_executable(test_sample_manager
    SampleManager_test.cpp
    ../main/SampleManager.cpp
)

target_include_directories(test_sample_manager PRIVATE
    ../main
)

add_test(
    NAME SampleManagerTests
    COMMAND test_sample_manager
)

# WavReader tests
add_executable(test_wav_reader
    WavReader_test.cpp
    ../main/WavReader.cpp
)

target_include_directories(test_wav_reader PRIVATE
    ../main
)

add_test(
    NAME WavReaderTests
    COMMAND test_wav_reader
)

# AudioEngine tests
add_executable(test_audio_engine
    AudioEngine_test.cpp
    ../main/AudioEngine.cpp
    ../main/WavReader.cpp
)

target_include_directories(test_audio_engine PRIVATE
    ../main
)

add_test(
    NAME AudioEngineTests
    COMMAND test_audio_engine
)