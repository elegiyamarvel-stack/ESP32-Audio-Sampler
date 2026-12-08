#include "input/InputScanner.hpp"

#include "esp_rom_sys.h"

InputScanner::InputScanner(MCP23017& expander)
    : expander_(expander)
{
}

esp_err_t InputScanner::Init()
{
    if (!expander_.IsReady()) {
        return ESP_ERR_INVALID_STATE;
    }

    // Preserve the verified board initialization sequence. All
    // Port A output latches start LOW before any matrix row is
    // temporarily changed to an output.
    esp_err_t err =
        expander_.WriteOutputA(0xFF, 0x00);
    if (err != ESP_OK) return err;

    // PA0-PA3 are matrix rows. PA5-PA7 are the volume encoder.
    // The current implementation leaves the complete port as
    // inputs while idle.
    err = expander_.SetDirectionA(0xFF, 0xFF);
    if (err != ESP_OK) return err;

    // PB0-PB3 are matrix columns. PB4-PB6 are the pitch encoder.
    err = expander_.SetDirectionB(0xFF, 0xFF);
    if (err != ESP_OK) return err;

    // Preserve PB7 while enabling pull-ups for matrix columns and
    // all three pitch encoder signals.
    err = expander_.SetPullupsB(
        static_cast<uint8_t>(
            BoardConfig::Input::Matrix::
                kColumnsPortBMask |
            BoardConfig::Input::PitchEncoder::kMask),
        true);
    if (err != ESP_OK) return err;

    // Preserve PA0-PA4 while enabling the volume encoder pull-ups.
    err = expander_.SetPullupsA(
        BoardConfig::Input::VolumeEncoder::kMask,
        true);

    if (err == ESP_OK) {
        matrixButtons_ = 0;
        currentRow_ = 0;
    }

    return err;
}

esp_err_t InputScanner::Scan(InputScanResult& result)
{
    if (!expander_.IsReady()) {
        return ESP_ERR_INVALID_STATE;
    }

    // Scan one matrix row per call so encoder sampling is not
    // delayed by a complete 4x4 matrix cycle.
    const uint8_t directions = static_cast<uint8_t>(
        0xFFU ^ (1U << currentRow_));
    esp_err_t err = expander_.SetDirectionA(
        0xFF, directions);

    if (err != ESP_OK) {
        RestoreRowsToInputs();
        return err;
    }

    esp_rom_delay_us(100);

    uint8_t portB = 0xFF;
    err = expander_.ReadPortB(portB);

    if (err != ESP_OK) {
        RestoreRowsToInputs();
        return err;
    }

    const uint8_t firstButton = static_cast<uint8_t>(
        currentRow_ *
        BoardConfig::Input::Matrix::kColumnCount);
    const uint16_t rowMask = static_cast<uint16_t>(
        0x0FU << firstButton);
    matrixButtons_ = static_cast<uint16_t>(
        matrixButtons_ & ~rowMask);

    for (uint8_t column = 0;
         column < BoardConfig::Input::Matrix::kColumnCount;
         ++column) {
        if ((portB & (1U << column)) == 0) {
            matrixButtons_ |= static_cast<uint16_t>(
                1U << (firstButton + column));
        }
    }

    uint8_t portA = 0xFF;
    err = expander_.ReadPortA(portA);
    if (err != ESP_OK) {
        RestoreRowsToInputs();
        return err;
    }

    result.matrixButtons = matrixButtons_;
    result.volumeEncoderPins =
        static_cast<uint8_t>(
            portA &
                BoardConfig::Input::VolumeEncoder::kMask);
    result.pitchEncoderPins =
        static_cast<uint8_t>(
            portB &
                BoardConfig::Input::PitchEncoder::kMask);

    currentRow_ = static_cast<uint8_t>(
        (currentRow_ + 1U) %
        BoardConfig::Input::Matrix::kRowCount);

    return ESP_OK;
}

esp_err_t InputScanner::RestoreRowsToInputs()
{
    return expander_.SetDirectionA(
        BoardConfig::Input::Matrix::kRowsPortAMask,
        BoardConfig::Input::Matrix::kRowsPortAMask);
}
