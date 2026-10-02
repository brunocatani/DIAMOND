#pragma once
#include "ChamberEjection.h"
#include <cstdint>
namespace RE {class TESObjectREFR;}
namespace diamond::native_casing {
    bool install() noexcept;
    void manual(std::uint32_t weaponForm) noexcept;
    bool eject(RE::TESObjectREFR*,const void* instance,ChamberEjection) noexcept;
}
