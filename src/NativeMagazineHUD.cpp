#include "PCH.h"
#include "NativeMagazineHUD.h"
#include <Windows.h>
#include <cstring>
#include <spdlog/spdlog.h>

namespace diamond::native_magazine_hud {
namespace {
using Visible=bool(*)(void*);
std::array<Visible,2> original{};
std::array<RolloverLease,2> leases;
std::atomic_uint32_t confirmed{},reported{};
bool ready{};
std::uint32_t pick(unsigned hand) noexcept {
    if(!ready||hand>1)return 0;
    auto* caster=*reinterpret_cast<void**>(REL::Module::get().base()+(hand?0x5AC7F10:0x5AC72B0));if(!caster)return 0;
    using Read=std::uint32_t*(*)(void*,std::uint32_t*);
    std::uint32_t value{};reinterpret_cast<Read>(REL::Module::get().base()+0x9D0CE0)(caster,&value);return value;
}
bool visible(unsigned hand,void* widget) noexcept {
    const auto native=original[hand](widget);const auto now=GetTickCount64();
    // Compare the live native target, not merely the object held in that hand.
    // Looking from a magazine to a workbench must immediately restore its UI.
    const bool suppressed=native&&leases[hand].pending(now)&&leases[hand].suppress(pick(hand),now);
    if(suppressed)confirmed.fetch_or(1u<<hand,std::memory_order_relaxed);
    return native&&!suppressed;
}
bool right(void* widget) noexcept {return visible(0,widget);}
bool left(void* widget) noexcept {return visible(1,widget);}
}
bool install() noexcept {
    if(ready)return true;
    const auto base=REL::Module::get().base();
    // Both wand constructors select these distinct tables. Their updates call
    // HUDComponentBase::Update, which tests slot 7 and owns hide/show fading.
    // No shared rollover strings, producer locks or native target data are edited.
    std::array slots{reinterpret_cast<std::uintptr_t*>(base+0x2D4E438+7*8),reinterpret_cast<std::uintptr_t*>(base+0x2D4E508+7*8)};
    constexpr std::uint8_t predicate[]{0x48,0x83,0xec,0x28,0x80,0xb9,0xf1,0,0,0,0};
    constexpr std::uint8_t reader[]{0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20};
    if(*slots[0]!=base+0xA22520||*slots[1]!=base+0xA22520||
       std::memcmp(reinterpret_cast<const void*>(base+0xA22520),predicate,sizeof(predicate))||
       std::memcmp(reinterpret_cast<const void*>(base+0x9D0CE0),reader,sizeof(reader))) {
        spdlog::error("Magazine native-label suppression qualification failed; original object prompts retained");return false;
    }
    original={reinterpret_cast<Visible>(*slots[0]),reinterpret_cast<Visible>(*slots[1])};
    REL::safe_write(reinterpret_cast<std::uintptr_t>(slots[0]),reinterpret_cast<std::uintptr_t>(&right));
    REL::safe_write(reinterpret_cast<std::uintptr_t>(slots[1]),reinterpret_cast<std::uintptr_t>(&left));ready=true;
    spdlog::info("Native wand object labels qualified; magazine-only visibility leases installed");return true;
}
std::array<Target,2> targets() noexcept {
    std::array<Target,2> result{};
    for(unsigned i=0;i<2;++i){const auto handle=pick(i);if(!handle)continue;
        RE::ObjectRefHandle native{};static_assert(sizeof(native)==sizeof(handle));std::memcpy(&native,&handle,sizeof(handle));
        const auto ref=native.get();if(ref&&!ref->IsDeleted()&&!ref->IsDisabled())result[i]={handle,ref->GetFormID()};}
    return result;
}
void replace(unsigned hand,std::uint32_t handle,bool active) noexcept {
    if(hand>=2)return;
    leases[hand].publish(handle,ready&&active,GetTickCount64());
    const auto bit=1u<<hand;
    if(active&&(confirmed.load(std::memory_order_relaxed)&bit)&&!(reported.fetch_or(bit)&bit))
        spdlog::info("Native magazine object label suppression confirmed by visibility callback: hand={}",hand?"left":"right");
}
}
