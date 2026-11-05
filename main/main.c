#include <stdio.h>

#include "freertos/FreeRTOS.h"
#include"freertos/task.h"
#include "esp_log.h"
#include "esp_system.h"

static const char *TAG = "AUDIO_SAMPLER";

void app_main(void)
{
    ESP_LOGI(TAG, "Audio Sampler started!");
    ESP_LOGI(TAG, "Board: ESP32-LyraT V4.3");
    ESP_LOGI(TAG, "Free heap: %lu bytes",(unsigned long)esp_get_free_heap_size());

    int counter = 0;

    while (1) {
        ESP_LOGI(TAG,"System running: %d",counter++);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }

}
