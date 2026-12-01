#pragma once

#include <cstdint>

#include "driver/i2c_master.h"
#include "esp_err.h"

// Low-level MCP23017 driver for the default BANK=0 register map.
//
// The class does not know about the matrix or rotary encoders.
// It only exposes masked configuration and port access. Access to
// the shared I2C bus must be serialized by the caller with the
// project-wide I2C mutex.
class MCP23017 {
public:
    explicit MCP23017(i2c_master_bus_handle_t bus);

    MCP23017(const MCP23017&) = delete;
    MCP23017& operator=(const MCP23017&) = delete;

    esp_err_t Init(
        uint8_t address,
        uint32_t sclSpeedHz);

    // A set bit in inputs configures the corresponding pin as an
    // input. A cleared bit configures it as an output.
    esp_err_t SetDirectionA(
        uint8_t mask,
        uint8_t inputs);
    esp_err_t SetDirectionB(
        uint8_t mask,
        uint8_t inputs);

    esp_err_t SetPullupsA(
        uint8_t mask,
        bool enabled);
    esp_err_t SetPullupsB(
        uint8_t mask,
        bool enabled);

    esp_err_t WriteOutputA(
        uint8_t mask,
        uint8_t value);
    esp_err_t WriteOutputB(
        uint8_t mask,
        uint8_t value);

    esp_err_t ReadPortA(uint8_t& value);
    esp_err_t ReadPortB(uint8_t& value);

    bool IsReady() const;

private:
    esp_err_t ReadInitialState();

    esp_err_t WriteRegister(
        uint8_t reg,
        uint8_t value);
    esp_err_t ReadRegister(
        uint8_t reg,
        uint8_t& value);

    esp_err_t UpdateRegister(
        uint8_t reg,
        uint8_t mask,
        uint8_t value,
        uint8_t& shadow);

    i2c_master_bus_handle_t bus_;
    i2c_master_dev_handle_t device_ = nullptr;

    uint8_t iodirA_ = 0xFF;
    uint8_t iodirB_ = 0xFF;
    uint8_t pullupsA_ = 0x00;
    uint8_t pullupsB_ = 0x00;
    uint8_t outputA_ = 0x00;
    uint8_t outputB_ = 0x00;
};
