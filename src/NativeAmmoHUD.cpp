#include "PCH.h"
#include "NativeAmmoHUD.h"
#include <Windows.h>
#include <spdlog/spdlog.h>
#include <cstring>

namespace diamond::native_ammo_hud {
namespace {
    using Visible=bool(*)(void*);
    Visible original{};
    VisibilityLease lease;
    std::atomic_bool suppressed{},reported{};
    bool visible(void* widget) noexcept {
        const bool native=original(widget),result=lease.visible(native,GetTickCount64());
        if(native&&!result)suppressed.store(true,std::memory_order_release);
        return result;
    }
}
bool install() noexcept {
    if(original)return true;
    // FO4VR HUDAmmoCounter constructor 0xA0DB70 selects table 0x2D48C98.
    // Slot 7 is the visibility predicate, called by HUDComponentBase's ordinary
    // update at 0xA22240, which handles both fade-out and restoration. Patching
    // this class's slot leaves health, AP and explosive widgets untouched.
    const auto base=REL::Module::get().base();
    auto* slot=reinterpret_cast<std::uintptr_t*>(base+0x2D48C98+7*8);
    constexpr std::uint8_t bytes[]{0x48,0x83,0xec,0x28,0x80,0xb9,0xf1,0,0,0,0};
    if(*slot!=base+0xA22520||std::memcmp(reinterpret_cast<const void*>(base+0xA22520),bytes,sizeof(bytes))!=0) {
        spdlog::error("Native ammo HUD visibility hook rejected: FO4VR widget does not match; native display retained");return false;
    }
    original=reinterpret_cast<Visible>(*slot);REL::safe_write(reinterpret_cast<std::uintptr_t>(slot),reinterpret_cast<std::uintptr_t>(&visible));
    spdlog::info("Native firearm ammo widget qualified; DIAMOND visibility lease installed");return true;
}
bool replace(bool active) noexcept {
    const bool effective=active&&original;lease.publish(effective,GetTickCount64());
    if(effective&&suppressed.load(std::memory_order_acquire)&&!reported.exchange(true))
        spdlog::info("Native firearm ammo counter suppression confirmed by its visibility callback");
    return effective;
}
}
