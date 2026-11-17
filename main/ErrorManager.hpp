
#pragma once

enum class SamplerError {
    None,
    SdCardUnavailable,
    FileNotFound,
    InvalidWav,
    AudioOutputFailed,
    CodecFailed,
    InputFailed,
    DisplayFailed
};

class ErrorManager {
public:
    void Set(SamplerError error) {
        current_ = error;
    }

    void Clear() {
        current_ = SamplerError::None;
    }

    SamplerError Get() const {
        return current_;
    }

    static const char* ToString(SamplerError error) {
        switch (error) {
            case SamplerError::None:
                return "OK";
            case SamplerError::SdCardUnavailable:
                return "SD CARD ERROR";
            case SamplerError::FileNotFound:
                return "FILE NOT FOUND";
            case SamplerError::InvalidWav:
                return "INVALID WAV";
            case SamplerError::AudioOutputFailed:
                return "AUDIO ERROR";
            case SamplerError::CodecFailed:
                return "CODEC ERROR";
            case SamplerError::InputFailed:
                return "INPUT ERROR";
            case SamplerError::DisplayFailed:
                return "DISPLAY ERROR";
        }
        return "UNKNOWN ERROR";
    }

private:
    SamplerError current_ = SamplerError::None;
};
