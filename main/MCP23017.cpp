
#include "MCP23017.hpp"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace {
constexpr uint8_t IODIRA = 0x00;
constexpr uint8_t IODIRB = 0x01;
constexpr uint8_t GPPUA  = 0x0C;
constexpr uint8_t GPIOA  = 0x12;
constexpr uint8_t GPIOB  = 0x13;
constexpr uint8_t IOCON  = 0x0A;
}

MCP23017::MCP23017(i2c_master_bus_handle_t bus)
    : bus_(bus)
{
}

esp_err_t MCP23017::WriteRegister(
    uint8_t reg, uint8_t value)
{
    if (!device_) return ESP_ERR_INVALID_STATE;

    uint8_t data[2] = {reg, value};

    return i2c_master_transmit(
        device_, data, sizeof(data), 100);
}

esp_err_t MCP23017::ReadRegister(
    uint8_t reg, uint8_t& value)
{
    if (!device_) return ESP_ERR_INVALID_STATE;

    return i2c_master_transmit_receive(
        device_, &reg, 1, &value, 1, 100);
}

esp_err_t MCP23017::Init(uint8_t address)
{
    if (!bus_ || device_) return ESP_ERR_INVALID_STATE;

    i2c_device_config_t config = {};
    config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    config.device_address = address;
    config.scl_speed_hz = 100000;

    esp_err_t err = i2c_master_bus_add_device(
        bus_, &config, &device_);

    if (err != ESP_OK) return err;

    // Use the default BANK=0 register layout.
    // PA0-PA7: input
    // PB0-PB3: output, PB4-PB7: input
    err = WriteRegister(IOCON, 0x00);
    if (err == ESP_OK) err = WriteRegister(GPIOB, 0x0F);
    if (err == ESP_OK) err = WriteRegister(IODIRA, 0xFF);
    if (err == ESP_OK) err = WriteRegister(IODIRB, 0xF0);
    if (err == ESP_OK) err = WriteRegister(GPPUA, 0x0F);

    if (err != ESP_OK) {
        i2c_master_bus_rm_device(device_);
        device_ = nullptr;
    }

    return err;
}

esp_err_t MCP23017::ReadButtons(uint16_t& pressed)
{
    pressed = 0;

    for (uint8_t column = 0; column < 4; ++column) {
        // Drive one column low; keep the others high.
        uint8_t outputs =
            static_cast<uint8_t>(
                0x0F & ~(1U << column));

        esp_err_t err = WriteRegister(GPIOB, outputs);
        if (err != ESP_OK) return err;

        // Allow the signals to settle.
        esp_rom_delay_us(50);

        uint8_t rows = 0;
        err = ReadRegister(GPIOA, rows);
        if (err != ESP_OK) return err;

        for (uint8_t row = 0; row < 4; ++row) {
            if ((rows & (1U << row)) == 0) {
                uint8_t pad = row * 4 + column;
                pressed |= static_cast<uint16_t>(1U << pad);
            }
        }
    }

    return WriteRegister(GPIOB, 0x0F);
}
