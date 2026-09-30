#pragma once
#include <atomic>
#include <cstdint>

namespace diamond::native_ammo_hud {
// ROCK's frame owner renews; the native HUD thread reads. Expiry restores the
// original widget if the publisher stops, without writing any engine objects.
class VisibilityLease {
public:
    void publish(bool active,std::uint64_t now) noexcept {until_.store(active?now+250:0,std::memory_order_release);}
    bool visible(bool nativeVisible,std::uint64_t now) const noexcept {return nativeVisible&&now>=until_.load(std::memory_order_acquire);}
private:std::atomic<std::uint64_t> until_{};
};
bool install() noexcept;
void replace(bool active) noexcept;
}
