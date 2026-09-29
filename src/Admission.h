#pragma once
#include "Profile.h"
#include <ROCK/Weapon.h>
#include <ROCK/WeaponParts.h>
#include <span>

namespace diamond {
    struct ResolvedForms {
        std::uint32_t weapon{};
        std::array<std::uint32_t,64> mods{};
        std::size_t modCount{};
    };
    bool matchesComposition(const ResolvedForms& expected,const rock::api::weapon::WeaponCompositionStateV1& state,
        std::span<const rock::api::weapon::WeaponCompositionEntryV1> entries) noexcept;

    // Catalog keys are valid only for the exact generation supplied. Duplicate
    // native paths fail closed; no "first similarly named node" fallback.
    std::uint64_t resolveSource(std::string_view path,std::uint64_t generation,
        std::span<const rock::api::weaponparts::SourceV1> sources) noexcept;
}
