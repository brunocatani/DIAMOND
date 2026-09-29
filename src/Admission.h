#pragma once
#include "Profile.h"
#include <ROCK/Weapon.h>
#include <ROCK/WeaponParts.h>
#include <span>

namespace diamond {
    struct ResolvedSlidePack {
        std::uint32_t weapon{};
        std::vector<std::vector<std::uint32_t>> slots;
        struct Variant {std::uint32_t receiver{},magazine{};};
        std::vector<Variant> variants;
    };
    // Returns a unique source-tested receiver/magazine profile. All remaining
    // active OMODs must belong to the exported, checked slot catalog.
    int selectSlideVariant(const ResolvedSlidePack&,const rock::api::weapon::WeaponCompositionStateV1&,
        std::span<const rock::api::weapon::WeaponCompositionEntryV1>) noexcept;
    enum class SourceBindingStatus {Ready,MissingFrame,MissingPart,WrongSlideParent,NoColliders,TooManyColliders};
    struct SourceBinding {
        SourceBindingStatus status{SourceBindingStatus::MissingFrame};
        std::uint64_t anchor{};
        std::array<std::uint64_t,64> tracks{};
        std::array<rock::api::weaponparts::WeaponPartTargetV1,rock::api::weaponparts::kMaxTargets> targets;
        std::uint32_t count{},failedTrack{};
    };
    SourceBinding bindSlideSources(const Profile&,std::uint64_t generation,
        std::span<const rock::api::weaponparts::SourceV1>) noexcept;

    // Catalog keys are valid only for the exact generation supplied. Duplicate
    // native paths fail closed; no "first similarly named node" fallback.
    std::uint64_t resolveSource(std::string_view path,std::uint64_t generation,
        std::span<const rock::api::weaponparts::SourceV1> sources) noexcept;
}
