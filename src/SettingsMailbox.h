#pragma once
#include "Settings.h"
#include <mutex>
#include <optional>
#include <utility>

namespace diamond {
// Settings writers (startup and RPS UI's configurator thread) publish only
// complete values. ROCK's frame callback never waits for a writer.
class SettingsMailbox {
public:
    void publish(const Config& config) {
        std::lock_guard lock(mutex_);pending_=config;
    }
    std::optional<Config> take() {
        std::unique_lock lock(mutex_,std::try_to_lock);
        if(!lock)return {};
        return std::exchange(pending_,{});
    }
private:
    std::mutex mutex_;
    std::optional<Config> pending_;
};
}
