
#include "drivers/SdCardManager.hpp"

#include <cstdio>

#include "BoardConfig.hpp"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "driver/sdmmc_host.h"

static const char* TAG = "SdCardManager";

esp_err_t SdCardManager::Mount()
{
    if (mounted_) {
        return ESP_ERR_INVALID_STATE;
    }

    ESP_LOGI(TAG, "Initializing microSD");

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = BoardConfig::SdCard::kSlot;

    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();

    // ESP32-LyraT V4.3: SDMMC one-line mode.
    slot.width = BoardConfig::SdCard::kBusWidth;

    esp_vfs_fat_mount_config_t mountConfig = {};
    mountConfig.format_if_mount_failed = false;
    mountConfig.max_files = 5;
    mountConfig.allocation_unit_size = 16 * 1024;

    esp_err_t err = esp_vfs_fat_sdmmc_mount(
        kMountPoint,
        &host,
        &slot,
        &mountConfig,
        &card_
    );

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Mount failed: %s",
                 esp_err_to_name(err));
        card_ = nullptr;
        return err;
    }

    mounted_ = true;

    ESP_LOGI(TAG, "microSD mounted at %s", kMountPoint);

    sdmmc_card_print_info(stdout, card_);

    return ESP_OK;
}

void SdCardManager::Unmount()
{
    if (!mounted_) {
        return;
    }

    esp_vfs_fat_sdcard_unmount(kMountPoint, card_);

    card_ = nullptr;
    mounted_ = false;

    ESP_LOGI(TAG, "microSD unmounted");
}

bool SdCardManager::IsMounted() const
{
    return mounted_;
}

bool SdCardManager::FileExists(
    const std::string& path) const
{
    if (!mounted_) {
        return false;
    }

    FILE* file = fopen(path.c_str(), "rb");

    if (file == nullptr) {
        return false;
    }

    fclose(file);
    return true;
}
