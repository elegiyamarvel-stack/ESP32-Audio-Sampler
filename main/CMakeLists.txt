
idf_component_register(
    SRCS
        "main.cpp"
        "SampleManager.cpp"
        "WavReader.cpp"
        "AudioEngine.cpp"
        "InputManager.cpp"
        "MCP23017.cpp"
        "SdCardManager.cpp"
        "ES8388Codec.cpp"
        "Esp32I2SAudioOutput.cpp"
        "DspAudioOutput.cpp"
        "DisplayManager.cpp"
        "RotaryEncoder.cpp"
        "VolumeControl.cpp"
        "PitchControl.cpp"
        "PlaybackRateAudioOutput.cpp"

    INCLUDE_DIRS
        "."

    PRIV_REQUIRES
        log
        freertos
        esp_driver_gpio
        esp_driver_i2c
        esp_driver_i2s
        esp_driver_sdmmc
        esp_rom
        fatfs
        sdmmc
)
