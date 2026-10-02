#pragma once
#include <array>
#include <atomic>
#include <cstdint>
namespace diamond::native_magazine_hud {
struct Target {std::uint32_t handle{},reference{};};
class RolloverLease {
public:
    void publish(std::uint32_t handle,bool active,std::uint64_t now) noexcept {
        handle_.store(active?handle:0,std::memory_order_relaxed);expires_.store(active?now+250:0,std::memory_order_release);
    }
    bool pending(std::uint64_t now) const noexcept {return now<expires_.load(std::memory_order_acquire);}
    bool suppress(std::uint32_t current,std::uint64_t now) const noexcept {return current&&pending(now)&&current==handle_.load(std::memory_order_relaxed);}
private:
    std::atomic<std::uint32_t> handle_{};
    std::atomic<std::uint64_t> expires_{};
};
bool install() noexcept;
std::array<Target,2> targets() noexcept; // right/primary, left/secondary
void replace(unsigned hand,std::uint32_t handle,bool active) noexcept;
}
