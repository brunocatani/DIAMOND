#pragma once
#include "MagazineAmmo.h"
#include <mutex>
#include <memory>
#include <atomic>
namespace F4SE {class SerializationInterface;}
namespace diamond {
class MagazinePersistence {
public:
    MagazinePersistence();
    ~MagazinePersistence();
    bool install() noexcept;
    bool installIdentityEvents() noexcept;
    bool ready() const noexcept; // requires frameLock
    bool applyIdentityEvents() noexcept; // requires frameLock; never waits
    // F4SE PreSave/PreLoad run before the native save/load routine. Stop new
    // frames there and drain the current one before native serialization locks
    // can be held. Serialize values only; never wait from an animation frame.
    std::unique_lock<std::mutex> frameLock() {
        if(paused_.load(std::memory_order_acquire))return {};
        std::unique_lock lock(mutex_,std::try_to_lock);
        if(lock&&paused_.load(std::memory_order_acquire))lock.unlock();return lock;
    }
    std::unique_lock<std::mutex> pauseFrames() {paused_.store(true,std::memory_order_release);return std::unique_lock(mutex_);}
    void resumeFrames() noexcept {paused_.store(false,std::memory_order_release);}
    MagazineAmmo& ammo() noexcept {return ammo_;}
    std::uint64_t epoch() const noexcept {return epoch_;} // requires frameLock
private:
    static void save(const F4SE::SerializationInterface*) noexcept;
    static void load(const F4SE::SerializationInterface*) noexcept;
    static void revert(const F4SE::SerializationInterface*) noexcept;
    std::mutex mutex_;
    std::atomic_bool paused_{};
    MagazineAmmo ammo_;
    std::uint64_t epoch_{};
    struct IdentityEvents;
    std::unique_ptr<IdentityEvents> identities_;
};
}
