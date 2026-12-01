#pragma once

#include "drivers/DisplayManager.hpp"
#include "model/DisplayState.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

class DisplayController {
public:
    DisplayController(
        DisplayManager& display,
        QueueHandle_t stateQueue);

    bool Start();
    void Publish(const DisplayState& state);

private:
    static void TaskEntry(void* argument);
    void Run();
    esp_err_t Render(const DisplayState& state);

    DisplayManager& display_;
    QueueHandle_t stateQueue_;
};
