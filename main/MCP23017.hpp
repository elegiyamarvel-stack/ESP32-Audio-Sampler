
#pragma once

#include <cstdint>

#include "esp_err.h"
#include "driver/i2c_master.h"
#include "esp_rom_sys.h"

class MCP23017 {
public:
    explicit MCP23017(i2c_master_bus_handle_t bus);

    esp_err_t Init(uint8_t address = 0x27);
    esp_err_t ReadButtons(uint16_t& pressed);

private:
    esp_err_t WriteRegister(uint8_t reg, uint8_t value);
    esp_err_t ReadRegister(uint8_t reg, uint8_t& value);

    i2c_master_bus_handle_t bus_;
    i2c_master_dev_handle_t device_ = nullptr;
};
