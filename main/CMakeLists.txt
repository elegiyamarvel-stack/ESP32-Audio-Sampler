
idf_component_register(
    SRCS
        "main.cpp"
        "Sample.cpp"
        "SampleManager.cpp"
        "WavReader.cpp"
        "AudioEngine.cpp"
        "InputManager.cpp"
    INCLUDE_DIRS "."
    PRIV_REQUIRES log
)
