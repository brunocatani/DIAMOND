#pragma once
#include "ChamberEjection.h"
#include <cstdint>
#include <array>
namespace RE {class TESObjectREFR;}
namespace rock::api {struct Transform;}
namespace rock::api::core {struct Snapshot;}
namespace rock::api::grab {struct Api;}
namespace diamond::native_casing {
    bool install() noexcept;
    void manual(std::uint32_t weaponForm) noexcept;
    bool eject(RE::TESObjectREFR*,const void* instance,ChamberEjection,const ChamberEjectionPlacement* origin=nullptr) noexcept;
    void update(const rock::api::core::Snapshot&,const rock::api::grab::Api*,std::uint64_t owner) noexcept;
    void resetMotion() noexcept;
    // Queue a just-created recoverable object through the same bounded native
    // physics initialization path as live cartridges. Never retain a pointer.
    bool launchReference(std::uint32_t reference,const std::array<float,3>& velocity,const std::array<float,3>& spin) noexcept;
}
