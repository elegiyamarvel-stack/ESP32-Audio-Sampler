
cmake_minimum_required(VERSION 3.16)

project(AudioSamplerTests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Threads REQUIRED)

enable_testing()

# Keep assert enabled in Release builds
add_compile_options(
    $<$<CXX_COMPILER_ID:MSVC>:/UNDEBUG>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>
)

# SampleManager tests
add_executable(test_sample_manager
    SampleManager_test.cpp
    ../main/model/SampleManager.cpp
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
    ../main/audio/WavReader.cpp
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
    ../main/audio/AudioEngine.cpp
    ../main/audio/WavReader.cpp
)

target_include_directories(test_audio_engine PRIVATE
    ../main
)

add_test(
    NAME AudioEngineTests
    COMMAND test_audio_engine
)



# Windows sampler with SoundTouch pitch and PCM gain
add_executable(sampler_demo
    SamplerDemo.cpp
    PitchAudioOutput.cpp
    WindowsAudioOutput.cpp
    ../main/model/SampleManager.cpp
    ../main/audio/WavReader.cpp
    ../main/audio/AudioEngine.cpp
    ../main/audio/PcmGainAudioOutput.cpp
)

target_include_directories(sampler_demo PRIVATE
    ../main
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(sampler_demo PRIVATE
    winmm
    SoundTouch
    Threads::Threads
)


# PCM gain, mute, clipping and chunking tests
add_executable(test_pcm_gain
    PcmGainAudioOutput_test.cpp
    ../main/audio/PcmGainAudioOutput.cpp
)

target_include_directories(test_pcm_gain PRIVATE
    ../main
)

add_test(
    NAME PcmGainAudioOutputTests
    COMMAND test_pcm_gain
)

# Rotary encoder and volume-state tests
add_executable(test_rotary_encoder
    RotaryEncoder_test.cpp
    ../main/input/RotaryEncoder.cpp
    ../main/audio/VolumeControl.cpp
)

target_include_directories(test_rotary_encoder PRIVATE
    ../main
)

add_test(
    NAME RotaryEncoderTests
    COMMAND test_rotary_encoder
)

# Streaming playback-rate pitch tests
add_executable(test_playback_rate
    PlaybackRateAudioOutput_test.cpp
    ../main/audio/PlaybackRateAudioOutput.cpp
    ../main/audio/PitchControl.cpp
    ../main/audio/VolumeControl.cpp
)

target_include_directories(test_playback_rate PRIVATE
    ../main
)

add_test(
    NAME PlaybackRateTests
    COMMAND test_playback_rate
)

# Fixed-capacity diagnostic error storage tests
add_executable(test_error_storage
    ErrorStorage_test.cpp
    ../main/diagnostics/ErrorStorage.cpp
)

target_include_directories(test_error_storage PRIVATE
    ../main
)

target_link_libraries(test_error_storage PRIVATE
    Threads::Threads
)

add_test(
    NAME ErrorStorageTests
    COMMAND test_error_storage
)

# Pure health-threshold fault injection tests
add_executable(test_health_policy
    HealthPolicy_test.cpp
)

target_include_directories(test_health_policy PRIVATE
    ../main
)

add_test(
    NAME HealthPolicyTests
    COMMAND test_health_policy
)

add_executable(test_display_time
    DisplayTime_test.cpp
)

target_include_directories(test_display_time PRIVATE
    ../main
)

add_test(
    NAME DisplayTimeTests
    COMMAND test_display_time
)
