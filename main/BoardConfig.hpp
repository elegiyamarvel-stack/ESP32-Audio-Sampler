#pragma once

#include <cstdint>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "driver/sdmmc_host.h"

namespace BoardConfig {

namespace I2c {

inline constexpr i2c_port_t kPort = I2C_NUM_0;
inline constexpr gpio_num_t kSda = GPIO_NUM_18;
inline constexpr gpio_num_t kScl = GPIO_NUM_23;
inline constexpr uint32_t kFrequencyHz = 100000;
inline constexpr uint8_t kGlitchIgnoreCount = 7;
inline constexpr bool kInternalPullups = true;

}

namespace Devices {

inline constexpr uint8_t kEs8388Address = 0x10;
inline constexpr uint8_t kMcp23017Address = 0x27;
inline constexpr uint8_t kOledPrimaryAddress = 0x3C;
inline constexpr uint8_t kOledSecondaryAddress = 0x3D;

}

namespace I2s {

inline constexpr i2s_port_t kPort = I2S_NUM_0;
inline constexpr gpio_num_t kMclk = GPIO_NUM_0;
inline constexpr gpio_num_t kBclk = GPIO_NUM_5;
inline constexpr gpio_num_t kWordSelect = GPIO_NUM_25;
inline constexpr gpio_num_t kDataOut = GPIO_NUM_26;
inline constexpr gpio_num_t kAmplifierEnable =
    GPIO_NUM_21;
inline constexpr uint32_t kInitialSampleRate = 44100;

}

namespace Input {

namespace Matrix {

inline constexpr uint8_t kRowsPortAMask = 0x0F;
inline constexpr uint8_t kColumnsPortBMask = 0x0F;
inline constexpr uint8_t kRowCount = 4;
inline constexpr uint8_t kColumnCount = 4;
inline constexpr uint8_t kButtonCount =
    kRowCount * kColumnCount;

}

namespace VolumeEncoder {

inline constexpr uint8_t kClkMask = 1U << 5U;
inline constexpr uint8_t kDtMask = 1U << 6U;
inline constexpr uint8_t kSwitchMask = 1U << 7U;
inline constexpr uint8_t kMask =
    kClkMask | kDtMask | kSwitchMask;

}

namespace PitchEncoder {

inline constexpr uint8_t kClkMask = 1U << 4U;
inline constexpr uint8_t kDtMask = 1U << 5U;
inline constexpr uint8_t kSwitchMask = 1U << 6U;
inline constexpr uint8_t kMask =
    kClkMask | kDtMask | kSwitchMask;

}

}

namespace SdCard {

inline constexpr int kSlot = SDMMC_HOST_SLOT_1;
inline constexpr uint8_t kBusWidth = 1;

}

}
