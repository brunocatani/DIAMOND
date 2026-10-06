#pragma once
#include "ChamberEjection.h"
#include <cstdint>
namespace RE {class TESObjectREFR;}
namespace rock::api::core {struct SnapshotV1;}
namespace rock::api::grab::v1_3 {struct Api;}
namespace diamond::native_casing {
    bool install() noexcept;
    void manual(std::uint32_t weaponForm) noexcept;
    bool eject(RE::TESObjectREFR*,const void* instance,ChamberEjection) noexcept;
    void update(const rock::api::core::SnapshotV1&,const rock::api::grab::v1_3::Api*,std::uint64_t owner) noexcept;
    void resetMotion() noexcept;
}
