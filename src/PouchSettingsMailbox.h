#pragma once
#include "AmmoPouch.h"
#include <mutex>
#include <optional>
#include <utility>

namespace diamond {
// PALM's F4SE task thread parses the file and publishes only complete values.
// ROCK's animation callback never waits for the producer or performs file I/O.
class PouchSettingsMailbox {
public:
    void publish(const PouchConfig& config) {
        std::lock_guard lock(mutex_);pending_=config;
    }
    std::optional<PouchConfig> take() {
        std::unique_lock lock(mutex_,std::try_to_lock);
        if(!lock)return {};
        return std::exchange(pending_,{});
    }
private:
    std::mutex mutex_;
    std::optional<PouchConfig> pending_;
};
}
