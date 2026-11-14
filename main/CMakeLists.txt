idf_component_register(
    SRCS
        "main.cpp"
        "SampleManager.cpp"
        "WavReader.cpp"
        "AudioEngine.cpp"
        "InputManager.cpp"
        "MCP23017.cpp"
        "SdCardManager.cpp"

    INCLUDE_DIRS
        "."

    PRIV_REQUIRES
        log
        esp_driver_i2c
        esp_driver_sdmmc
        esp_rom
        fatfs
        sdmmc
)
