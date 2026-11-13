
#pragma once

#include "Sample.hpp"

class AudioEngine {
public:
    bool Play(const Sample& sample);
    void Stop();
};
