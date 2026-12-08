#pragma once

#include <cstdint>

enum class SystemState : uint8_t {
    Starting,
    Ready,
    Degraded,
    Recovering,
    Fatal
};
