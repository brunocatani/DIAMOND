#pragma once
#include "Magazine.h"
#include "ContentLimits.h"
#include <ROCK/GrabV1_3.h>
#include <ROCK/Hands.h>
#include <ROCK/Core.h>
#include <ROCK/References.h>
#include <ROCK/Animation.h>

namespace diamond {
    struct WorldMagazineGrip {std::uint32_t baseForm{};const MagazineProfile* profile{};};
    // Use only explicitly authored hands. Never mirror saved finger matrices
    // onto an unauthored skeleton (the existing Glock library is left-only).
    class MagazineHands {
    public:
        static constexpr std::size_t kMaxProfiles=content_limits::worldObjects;
        void connect(rock::api::OwnerToken owner,const rock::api::grab::v1_3::Api* grab,
            const rock::api::hands::ApiV1* hands,const rock::api::references::ApiV1* refs,const rock::api::animation::ApiV1* animation) noexcept {
            owner_=owner;grab_=grab;hands_=hands;refs_=refs;animation_=animation;
        }
        void profiles(std::span<const WorldMagazineGrip> values) noexcept;
        bool update(const rock::api::core::SnapshotV1& frame,bool reloadOwnsHand){return update(frame,reloadOwnsHand?rock::api::Hand::Left:rock::api::Hand::None,rock::api::Hand::None);}
        bool update(const rock::api::core::SnapshotV1&,rock::api::Hand reloadHand,rock::api::Hand operatingHand);

        bool clear() noexcept;
    private:
        std::array<WorldMagazineGrip,kMaxProfiles> profiles_{};
        rock::api::OwnerToken owner_{};
        const rock::api::grab::v1_3::Api* grab_{};
        const rock::api::hands::ApiV1* hands_{};
        const rock::api::references::ApiV1* refs_{};
        const rock::api::animation::ApiV1* animation_{};
        bool updateHand(const rock::api::core::SnapshotV1&,rock::api::Hand,bool);
        bool clearHand(rock::api::Hand) noexcept;
        std::array<bool,2> target_{},pose_{};
    };
}
