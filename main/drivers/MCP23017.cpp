#include "drivers/MCP23017.hpp"

namespace {

// MCP23017 registers with IOCON.BANK = 0.
constexpr uint8_t IODIRA = 0x00;
constexpr uint8_t IODIRB = 0x01;
constexpr uint8_t GPPUA  = 0x0C;
constexpr uint8_t GPPUB  = 0x0D;
constexpr uint8_t GPIOA  = 0x12;
constexpr uint8_t GPIOB  = 0x13;
constexpr uint8_t OLATA  = 0x14;
constexpr uint8_t OLATB  = 0x15;

}

MCP23017::MCP23017(i2c_master_bus_handle_t bus)
    : bus_(bus)
{
}

esp_err_t MCP23017::Init(
    uint8_t address,
    uint32_t sclSpeedHz)
{
    if (!bus_ || device_) {
        return ESP_ERR_INVALID_STATE;
    }

    i2c_device_config_t config = {};
    config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    config.device_address = address;
    config.scl_speed_hz = sclSpeedHz;

    esp_err_t err = i2c_master_bus_add_device(
        bus_, &config, &device_);

    if (err != ESP_OK) {
        return err;
    }

    // Do not rewrite IOCON or any GPIO configuration here.
    // Capture the actual hardware state so future masked updates
    // preserve pins owned by other functions.
    err = ReadInitialState();

    if (err != ESP_OK) {
        i2c_master_bus_rm_device(device_);
        device_ = nullptr;
    }

    return err;
}

esp_err_t MCP23017::ReadInitialState()
{
    esp_err_t err = ReadRegister(IODIRA, iodirA_);
    if (err != ESP_OK) return err;

    err = ReadRegister(IODIRB, iodirB_);
    if (err != ESP_OK) return err;

    err = ReadRegister(GPPUA, pullupsA_);
    if (err != ESP_OK) return err;

    err = ReadRegister(GPPUB, pullupsB_);
    if (err != ESP_OK) return err;

    err = ReadRegister(OLATA, outputA_);
    if (err != ESP_OK) return err;

    return ReadRegister(OLATB, outputB_);
}

esp_err_t MCP23017::WriteRegister(
    uint8_t reg,
    uint8_t value)
{
    if (!device_) {
        return ESP_ERR_INVALID_STATE;
    }

    const uint8_t data[] = {reg, value};

    return i2c_master_transmit(
        device_, data, sizeof(data), 100);
}

esp_err_t MCP23017::ReadRegister(
    uint8_t reg,
    uint8_t& value)
{
    if (!device_) {
        return ESP_ERR_INVALID_STATE;
    }

    return i2c_master_transmit_receive(
        device_, &reg, 1, &value, 1, 100);
}

esp_err_t MCP23017::UpdateRegister(
    uint8_t reg,
    uint8_t mask,
    uint8_t value,
    uint8_t& shadow)
{
    if (!device_) {
        return ESP_ERR_INVALID_STATE;
    }

    const uint8_t next = static_cast<uint8_t>(
        (shadow & static_cast<uint8_t>(~mask)) |
        (value & mask));

    if (next == shadow) {
        return ESP_OK;
    }

    const esp_err_t err = WriteRegister(reg, next);

    if (err == ESP_OK) {
        shadow = next;
    }

    return err;
}

esp_err_t MCP23017::SetDirectionA(
    uint8_t mask,
    uint8_t inputs)
{
    return UpdateRegister(
        IODIRA, mask, inputs, iodirA_);
}

esp_err_t MCP23017::SetDirectionB(
    uint8_t mask,
    uint8_t inputs)
{
    return UpdateRegister(
        IODIRB, mask, inputs, iodirB_);
}

esp_err_t MCP23017::SetPullupsA(
    uint8_t mask,
    bool enabled)
{
    return UpdateRegister(
        GPPUA,
        mask,
        enabled ? mask : 0x00,
        pullupsA_);
}

esp_err_t MCP23017::SetPullupsB(
    uint8_t mask,
    bool enabled)
{
    return UpdateRegister(
        GPPUB,
        mask,
        enabled ? mask : 0x00,
        pullupsB_);
}

esp_err_t MCP23017::WriteOutputA(
    uint8_t mask,
    uint8_t value)
{
    return UpdateRegister(
        OLATA, mask, value, outputA_);
}

esp_err_t MCP23017::WriteOutputB(
    uint8_t mask,
    uint8_t value)
{
    return UpdateRegister(
        OLATB, mask, value, outputB_);
}

esp_err_t MCP23017::ReadPortA(uint8_t& value)
{
    return ReadRegister(GPIOA, value);
}

esp_err_t MCP23017::ReadPortB(uint8_t& value)
{
    return ReadRegister(GPIOB, value);
}

bool MCP23017::IsReady() const
{
    return device_ != nullptr;
}
