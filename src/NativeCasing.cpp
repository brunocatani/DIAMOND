#include "PCH.h"
#include "NativeCasing.h"
#include <Windows.h>
#include <atomic>
#include <cstring>
#include <spdlog/spdlog.h>

namespace diamond::native_casing {
namespace {
    using Eject=void*(*)(RE::TESObjectREFR*,const void*,std::uint32_t);
    Eject original{};
    // Frame owner publishes a short lease; an engine event can read it on
    // another thread without borrowing frame, actor or equipped-item pointers.
    std::atomic<std::uint64_t> lease{};
    void* event(RE::TESObjectREFR* actor,const void* instance,std::uint32_t index) noexcept {
        const auto value=lease.load(std::memory_order_acquire);
        const auto form=static_cast<std::uint32_t>(value),deadline=static_cast<std::uint32_t>(value>>32);
        const auto remaining=static_cast<std::int32_t>(deadline-GetTickCount());
        const auto* weapon=instance?*static_cast<RE::TESForm* const*>(instance):nullptr;
        if(form&&remaining>0&&remaining<=250&&actor==RE::PlayerCharacter::GetSingleton()&&index==0&&weapon&&weapon->formID==form)return nullptr;
        return original(actor,instance,index);
    }
}
bool install() noexcept {
    if(original)return true;
    // FO4VR EjectShellCasingHandler::executeHandler, verified in the VR
    // disassembly. Patch its one call, not ROCK's hooked eject-function entry.
    const auto base=REL::Module::get().base(),site=base+0xFF41D9;
    const auto* bytes=reinterpret_cast<const std::uint8_t*>(site);
    std::int32_t displacement{};std::memcpy(&displacement,bytes+1,4);
    constexpr std::uint8_t setup[]{0x48,0x8d,0x54,0x24,0x28,0x44,0x8b,0xc3,0x48,0x8b,0xcd};
    if(bytes[0]!=0xe8||site+5+displacement!=base+0x330C80||std::memcmp(bytes-sizeof(setup),setup,sizeof(setup))) {
        spdlog::error("Manual bolt casing hook rejected: native event call does not match FO4VR");return false;
    }
    original=reinterpret_cast<Eject>(base+0x330C80);
    F4SE::AllocTrampoline(32);F4SE::GetTrampoline().write_call<5>(site,&event);
    spdlog::info("Manual bolt casing event qualified; physical cycling owns ejection only while leased");return true;
}
void manual(std::uint32_t form) noexcept {
    lease.store(form&&original?(std::uint64_t(GetTickCount()+250)<<32)|form:0,std::memory_order_release);
}
}
