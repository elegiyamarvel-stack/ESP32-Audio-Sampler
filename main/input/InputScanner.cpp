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
    return expander_.SetPullupsA(
        BoardConfig::Input::VolumeEncoder::kMask,
        true);
}

esp_err_t InputScanner::Scan(InputScanResult& result)
{
    if (!expander_.IsReady()) {
        return ESP_ERR_INVALID_STATE;
    }

    result = {};

    for (uint8_t row = 0;
         row < BoardConfig::Input::Matrix::kRowCount;
         ++row) {
        // Selected PA row is an output. Its OLATA bit is already
        // LOW. Remaining rows and both encoders stay inputs.
        const uint8_t directions = static_cast<uint8_t>(
            0xFFU ^ (1U << row));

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

        for (uint8_t column = 0;
             column <
                BoardConfig::Input::Matrix::kColumnCount;
             ++column) {
            if ((portB & (1U << column)) == 0) {
                const uint8_t index =
                    static_cast<uint8_t>(
                        row *
                            BoardConfig::Input::Matrix::
                                kColumnCount +
                        column);

                result.matrixButtons |=
                    static_cast<uint16_t>(
                        1U << index);
            }
        }
    }

    esp_err_t err = RestoreRowsToInputs();
    if (err != ESP_OK) return err;

    uint8_t portA = 0xFF;
    err = expander_.ReadPortA(portA);
    if (err != ESP_OK) return err;

    uint8_t portB = 0xFF;
    err = expander_.ReadPortB(portB);
    if (err != ESP_OK) return err;

    result.volumeEncoderPins =
        static_cast<uint8_t>(
            portA &
                BoardConfig::Input::VolumeEncoder::kMask);
    result.pitchEncoderPins =
        static_cast<uint8_t>(
            portB &
                BoardConfig::Input::PitchEncoder::kMask);

    return ESP_OK;
}

esp_err_t InputScanner::RestoreRowsToInputs()
{
    return expander_.SetDirectionA(
        BoardConfig::Input::Matrix::kRowsPortAMask,
        BoardConfig::Input::Matrix::kRowsPortAMask);
}
