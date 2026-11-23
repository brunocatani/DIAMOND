#pragma once
#include <ROCK/Core.h>
#include <ROCK/Grab.h>
#include <ROCK/Input.h>
#include <ROCK/Weapon.h>

namespace diamond {
// DIAMOND reloads the weapon in the first equipment slot. With a weapon in each
// hand, unequipping (holstering) one moves the other into slot 0, which is how
// the one-at-a-time two-handed akimbo reload reaches it.
inline constexpr std::uint32_t kReloadWeaponSlot=0;

// The hand assigned the reload weapon's firing role, or None.
inline rock::api::Hand firingHand(const rock::api::weapon::Api& api,rock::api::OwnerToken owner) noexcept {
    rock::api::weapon::WeaponState state{};
    if(api.getWeaponState(owner,kReloadWeaponSlot,&state)!=rock::api::Status::Ok)return rock::api::Hand::None;
    return state.firingHand;
}

// A hand that holds and grips nothing in this frame's publication: free to
// take a magazine or an operating part.
inline bool handoffAvailable(const rock::api::grab::HandInteractionState& h,const rock::api::core::Snapshot& f,rock::api::Hand side) noexcept {
    constexpr auto occupied=(1u<<5)|(1u<<6)|(1u<<7)|(1u<<8)|(1u<<10)|(1u<<12)|(1u<<13)|(1u<<14)|(1u<<22)|(1u<<23);
    // ROCK permits ForceGrab from SelectedClose/SelectedFar. Those snapshots
    // have LooseObject set even though no object is held; a pouch's stricter
    // idle-only supply test would strand the handoff next to its own magazine.
    using rock::api::grab::HandInteractionPhase;
    return h.hand==side&&(h.flags&1)&&!(h.flags&occupied)&&!h.heldBodyCount&&
        (h.phase==HandInteractionPhase::Idle||h.phase==HandInteractionPhase::Touching||h.phase==HandInteractionPhase::Selecting)&&
        h.worldGeneration==f.sample.worldGeneration&&h.skeletonGeneration==f.sample.skeletonGeneration&&h.providerGeneration==f.sample.providerGeneration&&
        h.frameIndex<=f.sample.frameIndex&&f.sample.frameIndex-h.frameIndex<=1;
}

// Reload gesture lease flags: ROCK's gameplay activation (workbench, use,
// take) keeps priority over the reload tap; BlockFire holds the firing
// trigger while the mechanism cannot fire.
inline std::uint32_t reloadGestureFlags(bool blockFire) noexcept {
    using rock::api::input::ReloadGestureFlag;
    return static_cast<std::uint32_t>(ReloadGestureFlag::GameplayPriority)|(blockFire?static_cast<std::uint32_t>(ReloadGestureFlag::BlockFire):0u);
}
}
