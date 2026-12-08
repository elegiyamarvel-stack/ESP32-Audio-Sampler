
#include "drivers/DisplayManager.hpp"

#include <cctype>
#include <cstring>

#include "esp_log.h"

namespace {

constexpr TickType_t kI2cLockTimeout =
    pdMS_TO_TICKS(100);

static const char* TAG = "DisplayManager";

// Font: digits 0-9 and letters A-Z, 5x7 pixels.
constexpr uint8_t font[][5] = {
    {0x3E,0x51,0x49,0x45,0x3E}, // 0
    {0x00,0x42,0x7F,0x40,0x00}, // 1
    {0x42,0x61,0x51,0x49,0x46}, // 2
    {0x21,0x41,0x45,0x4B,0x31}, // 3
    {0x18,0x14,0x12,0x7F,0x10}, // 4
    {0x27,0x45,0x45,0x45,0x39}, // 5
    {0x3C,0x4A,0x49,0x49,0x30}, // 6
    {0x01,0x71,0x09,0x05,0x03}, // 7
    {0x36,0x49,0x49,0x49,0x36}, // 8
    {0x06,0x49,0x49,0x29,0x1E}, // 9
    {0x7E,0x11,0x11,0x11,0x7E}, // A
    {0x7F,0x49,0x49,0x49,0x36}, // B
    {0x3E,0x41,0x41,0x41,0x22}, // C
    {0x7F,0x41,0x41,0x22,0x1C}, // D
    {0x7F,0x49,0x49,0x49,0x41}, // E
    {0x7F,0x09,0x09,0x09,0x01}, // F
    {0x3E,0x41,0x49,0x49,0x7A}, // G
    {0x7F,0x08,0x08,0x08,0x7F}, // H
    {0x00,0x41,0x7F,0x41,0x00}, // I
    {0x20,0x40,0x41,0x3F,0x01}, // J
    {0x7F,0x08,0x14,0x22,0x41}, // K
    {0x7F,0x40,0x40,0x40,0x40}, // L
    {0x7F,0x02,0x0C,0x02,0x7F}, // M
    {0x7F,0x04,0x08,0x10,0x7F}, // N
    {0x3E,0x41,0x41,0x41,0x3E}, // O
    {0x7F,0x09,0x09,0x09,0x06}, // P
    {0x3E,0x41,0x51,0x21,0x5E}, // Q
    {0x7F,0x09,0x19,0x29,0x46}, // R
    {0x46,0x49,0x49,0x49,0x31}, // S
    {0x01,0x01,0x7F,0x01,0x01}, // T
    {0x3F,0x40,0x40,0x40,0x3F}, // U
    {0x1F,0x20,0x40,0x20,0x1F}, // V
    {0x7F,0x20,0x18,0x20,0x7F}, // W
    {0x63,0x14,0x08,0x14,0x63}, // X
    {0x03,0x04,0x78,0x04,0x03}, // Y
    {0x61,0x51,0x49,0x45,0x43}  // Z
};

const uint8_t* Glyph(char ch)
{
    static const uint8_t blank[5] = {};
    static const uint8_t dash[5] =
        {0x08,0x08,0x08,0x08,0x08};
    static const uint8_t colon[5] =
        {0x00,0x36,0x36,0x00,0x00};
    static const uint8_t percent[5] =
        {0x63,0x13,0x08,0x64,0x63};
    static const uint8_t slash[5] =
        {0x20,0x10,0x08,0x04,0x02};

    if (ch >= '0' && ch <= '9') {
        return font[ch - '0'];
    }

    ch = static_cast<char>(
        std::toupper(static_cast<unsigned char>(ch)));

    if (ch >= 'A' && ch <= 'Z') {
        return font[10 + ch - 'A'];
    }

    if (ch == '-') return dash;
    if (ch == ':') return colon;
    if (ch == '%') return percent;
    if (ch == '/') return slash;

    return blank;
}

}

DisplayManager::DisplayManager(
    i2c_master_bus_handle_t bus,
    SemaphoreHandle_t i2cMutex)
    : bus_(bus),
      i2cMutex_(i2cMutex)
{
}

esp_err_t DisplayManager::Transmit(
    const uint8_t* data,
    size_t size)
{
    if (!device_ || !i2cMutex_) {
        return ESP_ERR_INVALID_STATE;
    }

    if (xSemaphoreTake(
            i2cMutex_,
            kI2cLockTimeout) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    const esp_err_t err = i2c_master_transmit(
        device_, data, size, 100);

    xSemaphoreGive(i2cMutex_);
    return err;
}

esp_err_t DisplayManager::SendCommand(uint8_t command)
{
    const uint8_t data[] = {0x00, command};

    return Transmit(data, sizeof(data));
}

esp_err_t DisplayManager::Init(
    uint8_t address,
    uint32_t sclSpeedHz)
{
    if (!bus_) {
        return ESP_ERR_INVALID_STATE;
    }

    if (device_) {
        if (ready_) {
            return ESP_ERR_INVALID_STATE;
        }

        i2c_master_bus_rm_device(device_);
        device_ = nullptr;
    }

    i2c_device_config_t config = {};
    config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    config.device_address = address;
    config.scl_speed_hz = sclSpeedHz;

    esp_err_t err = i2c_master_bus_add_device(
        bus_, &config, &device_);

    if (err != ESP_OK) return err;

    // SSD1306 initialization for 128x64 display.
    const uint8_t commands[] = {
        0xAE,       // Display OFF
        0xD5, 0x80, // Clock
        0xA8, 0x3F, // Multiplex 64
        0xD3, 0x00, // Offset
        0x40,       // Start line
        0x8D, 0x14, // Charge pump ON
        0x20, 0x00, // Horizontal addressing
        0xA1,       // Segment remap
        0xC8,       // COM scan direction
        0xDA, 0x12, // COM pins
        0x81, 0x7F, // Contrast
        0xD9, 0xF1, // Precharge
        0xDB, 0x40, // VCOMH
        0xA4,
        0xA6,
        0x2E,
        0xAF        // Display ON
    };

    for (uint8_t cmd : commands) {
        err = SendCommand(cmd);

        if (err != ESP_OK) {
            i2c_master_bus_rm_device(device_);
            device_ = nullptr;
            ready_ = false;
            return err;
        }
    }

    ready_ = true;
    hasSentFramebuffer_ = false;
    Clear();

    err = SendBuffer();

    if (err != ESP_OK) {
        i2c_master_bus_rm_device(device_);
        device_ = nullptr;
        ready_ = false;
    }

    return err;
}

void DisplayManager::Clear()
{
    framebuffer_.fill(0);
}

void DisplayManager::DrawText(
    uint8_t x, uint8_t page, const char* text)
{
    if (!text || page >= 8) return;

    size_t cursor = x;

    while (*text && cursor + 5 < 128) {
        const uint8_t* glyph = Glyph(*text++);

        for (size_t col = 0; col < 5; ++col) {
            framebuffer_[page * 128 + cursor++] =
                glyph[col];
        }

        framebuffer_[page * 128 + cursor++] = 0x00;
    }
}

esp_err_t DisplayManager::SendBuffer()
{
    if (!device_) return ESP_ERR_INVALID_STATE;

    constexpr size_t kPageSize = 128;
    constexpr size_t kChunkSize = 32;

    for (uint8_t page = 0; page < 8; ++page) {
        const size_t pageOffset =
            static_cast<size_t>(page) * kPageSize;

        if (hasSentFramebuffer_ &&
            std::memcmp(
                framebuffer_.data() + pageOffset,
                sentFramebuffer_.data() + pageOffset,
                kPageSize) == 0) {
            continue;
        }

        const uint8_t addressing[] = {
            0x00, 0x21, 0x00, 0x7F,
            0x22, page, page
        };
        esp_err_t err =
            Transmit(addressing, sizeof(addressing));

        if (err != ESP_OK) return err;

        for (size_t offset = 0;
             offset < kPageSize;
             offset += kChunkSize) {
            uint8_t packet[kChunkSize + 1] = {0x40};

            std::memcpy(
                packet + 1,
                framebuffer_.data() +
                    pageOffset + offset,
                kChunkSize);

            err = Transmit(packet, sizeof(packet));

            if (err != ESP_OK) return err;
        }

        std::memcpy(
            sentFramebuffer_.data() + pageOffset,
            framebuffer_.data() + pageOffset,
            kPageSize);
    }

    hasSentFramebuffer_ = true;
    return ESP_OK;
}

esp_err_t DisplayManager::Show(
    const char* line1,
    const char* line2,
    const char* line3,
    const char* line4,
    const char* line5,
    const char* line6)
{
    if (!ready_) return ESP_ERR_INVALID_STATE;

    Clear();

    if (line6 != nullptr) {
        DrawText(0, 0, line1);
        DrawText(0, 1, line2);
        DrawText(0, 2, line3);
        DrawText(0, 3, line4);
        DrawText(0, 5, line5);
        DrawText(0, 7, line6);
    } else if (line5 != nullptr) {
        DrawText(0, 0, line1);
        DrawText(0, 1, line2);
        DrawText(0, 3, line3);
        DrawText(0, 5, line4);
        DrawText(0, 7, line5);
    } else {
        DrawText(0, 0, line1);
        DrawText(0, 2, line2);
        DrawText(0, 4, line3);
        DrawText(0, 6, line4);
    }

    esp_err_t err = SendBuffer();

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "OLED update failed: %s",
                 esp_err_to_name(err));
        ready_ = false;
    }

    return err;
}

bool DisplayManager::IsReady() const
{
    return ready_;
}
