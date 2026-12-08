#pragma once

#include <cstdint>

class ErrorStorage;

namespace TaskWatchdog {

bool RegisterCurrent(
    ErrorStorage& errors,
    uint32_t context);
void Reset();
void UnregisterCurrent();

}
