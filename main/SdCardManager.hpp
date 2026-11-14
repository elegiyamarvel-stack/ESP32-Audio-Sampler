
#pragma once

#include <string>

#include "esp_err.h"
#include "sdmmc_cmd.h"

class SdCardManager {
public:
    esp_err_t Mount();
    void Unmount();

    bool IsMounted() const;
    bool FileExists(const std::string& path) const;

private:
    static constexpr const char* kMountPoint = "/sdcard";

    sdmmc_card_t* card_ = nullptr;
    bool mounted_ = false;
};
