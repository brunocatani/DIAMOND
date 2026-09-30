#pragma once
#include "Magazine.h"
#include <ROCK/GrabV1_3.h>
#include <ROCK/Hands.h>
#include <ROCK/Core.h>
#include <ROCK/References.h>
#include <ROCK/Animation.h>

namespace diamond {
    struct WorldMagazineGrip {std::uint32_t baseForm{};const MagazineProfile* profile{};};
    // The currently authored reload hand is left. Exact saved finger matrices
    // must never be guessed/mirrored onto an unauthored right-hand skeleton.
    class MagazineHands {
    public:
        void connect(rock::api::OwnerToken owner,const rock::api::grab::v1_3::Api* grab,
            const rock::api::hands::ApiV1* hands,const rock::api::references::ApiV1* refs,const rock::api::animation::ApiV1* animation) noexcept {
            owner_=owner;grab_=grab;hands_=hands;refs_=refs;animation_=animation;
        }
        void profiles(std::span<const WorldMagazineGrip> values) noexcept;
        bool update(const rock::api::core::SnapshotV1&,bool reloadOwnsHand);
        bool clear() noexcept;
    private:
        std::array<WorldMagazineGrip,14> profiles_{};
        rock::api::OwnerToken owner_{};
        const rock::api::grab::v1_3::Api* grab_{};
        const rock::api::hands::ApiV1* hands_{};
        const rock::api::references::ApiV1* refs_{};
        const rock::api::animation::ApiV1* animation_{};
        bool target_{},pose_{};
    };
}
