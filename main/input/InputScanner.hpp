#pragma once

#include <cstdint>

#include "BoardConfig.hpp"
#include "drivers/MCP23017.hpp"
#include "esp_err.h"

struct InputScanResult {
    uint16_t matrixButtons = 0;
    uint8_t volumeEncoderPins = 0;
    uint8_t pitchEncoderPins = 0;
};

// Board-specific input scanner built on the low-level MCP23017
// driver. The caller must hold the shared I2C mutex for the full
// Init() or Scan() operation.
class InputScanner {
public:
    explicit InputScanner(MCP23017& expander);

    esp_err_t Init();
    esp_err_t Scan(InputScanResult& result);

private:
    esp_err_t RestoreRowsToInputs();

    MCP23017& expander_;
    uint16_t matrixButtons_ = 0;
    uint8_t currentRow_ = 0;
};
