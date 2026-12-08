#pragma once

#include <atomic>

#include "model/SystemState.hpp"

class SystemStatus {
public:
    void SetState(SystemState state)
    {
        state_.store(
            state,
            std::memory_order_release);
    }

    SystemState GetState() const
    {
        return state_.load(
            std::memory_order_acquire);
    }

private:
    std::atomic<SystemState> state_{
        SystemState::Starting};
};
