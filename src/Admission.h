#pragma once
#include "Profile.h"
#include <ROCK/Weapon.h>
#include <ROCK/WeaponParts.h>
#include <span>

namespace diamond {
    struct ResolvedSlidePack {
        std::uint32_t weapon{};
        std::uint32_t magazineAttachPoint{},standardReceiver{};
        struct Variant {std::uint32_t receiver{},magazine{},operatingPart{};};
        std::vector<Variant> variants;
        std::uint32_t operatingAttachPoint{};
        std::vector<std::uint32_t> embeddedMagazineReceivers,blockedMods;
        std::vector<std::uint32_t> magazineCollections;
        std::vector<std::uint32_t> weaponAliases;
        bool acceptsWeapon(std::uint32_t actual) const noexcept;
    };
    // Only a magazine or operating part with a different model gates admission.
    // Prefer a known receiver's complete curve; otherwise the standard
    // (anchor) receiver's, then any authored receiver's for that magazine.
    using CompatiblePart = bool(*)(std::uint32_t actual,std::uint32_t authored) noexcept;
    int selectSlideVariant(const ResolvedSlidePack&,const rock::api::weapon::WeaponCompositionStateV1&,
        std::span<const rock::api::weapon::WeaponCompositionEntryV1>,CompatiblePart compatible=nullptr) noexcept;
    enum class SourceBindingStatus {Ready,MissingFrame,MissingPart,NoColliders,TooManyColliders};
    struct SourceBinding {
        SourceBindingStatus status{SourceBindingStatus::MissingFrame};
        std::uint64_t anchor{};
        std::array<std::uint64_t,64> tracks{};
        std::array<rock::api::weaponparts::WeaponPartTargetV1,rock::api::weaponparts::kMaxTargets> targets;
        std::uint32_t count{},failedTrack{};
    };
    SourceBinding bindSlideSources(const Profile&,std::uint32_t weaponForm,std::uint64_t generation,
        std::span<const rock::api::weaponparts::SourceV1>) noexcept;

    // Catalog keys are valid only for the exact generation supplied. Duplicate
    // native paths fail closed. Known attachment wrappers may separate HKX
    // bones; never skip an animated bone or choose the first named node.
    // absent is true only when no catalog node has the requested leaf name.
    std::uint64_t resolveSource(std::string_view path,std::uint32_t weaponForm,std::uint64_t generation,
        std::span<const rock::api::weaponparts::SourceV1> sources,bool* absent=nullptr) noexcept;
}
