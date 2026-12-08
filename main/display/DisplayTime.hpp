#pragma once

#include <cstdint>

namespace DisplayTime {

constexpr uint32_t WholeSeconds(uint32_t milliseconds)
{
    return milliseconds / 1000U;
}

}
