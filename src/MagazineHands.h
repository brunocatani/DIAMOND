#pragma once
#include "Magazine.h"
#include <vector>
#include <ROCK/Grab.h>
#include <ROCK/Hands.h>
#include <ROCK/Core.h>
#include <ROCK/Grab.h>
#include <ROCK/Animation.h>

namespace diamond {
    struct WorldMagazineGrip {std::uint32_t baseForm{};const MagazineProfile* profile{};};
    // Use only explicitly authored hands. Never mirror saved finger matrices
    // onto an unauthored skeleton (the existing Glock library is left-only).
    class MagazineHands {
    public:
        void connect(rock::api::OwnerToken owner,const rock::api::grab::Api* grab,
            const rock::api::hands::Api* hands,const rock::api::animation::Api* animation) noexcept {
            owner_=owner;grab_=grab;hands_=hands;animation_=animation;
        }
        void profiles(std::span<const WorldMagazineGrip> values);
        bool update(const rock::api::core::Snapshot& frame,bool reloadOwnsHand){return update(frame,reloadOwnsHand?rock::api::Hand::Left:rock::api::Hand::None,rock::api::Hand::None);}
        bool update(const rock::api::core::Snapshot&,rock::api::Hand reloadHand,rock::api::Hand operatingHand);

        bool clear() noexcept;
    private:
        // Built during GameDataReady; frame callbacks only perform lookups.
        std::vector<WorldMagazineGrip> profiles_;
        rock::api::OwnerToken owner_{};
        const rock::api::grab::Api* grab_{};
        const rock::api::hands::Api* hands_{};
        const rock::api::animation::Api* animation_{};
        bool updateHand(const rock::api::core::Snapshot&,rock::api::Hand,bool);
        bool clearHand(rock::api::Hand) noexcept;
        std::array<bool,2> target_{},pose_{};
    };
}
