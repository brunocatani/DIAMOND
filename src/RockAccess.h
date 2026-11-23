#pragma once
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

// Reload gesture lease flags: ROCK's gameplay activation (workbench, use,
// take) keeps priority over the reload tap; BlockFire holds the firing
// trigger while the mechanism cannot fire.
inline std::uint32_t reloadGestureFlags(bool blockFire) noexcept {
    using rock::api::input::ReloadGestureFlag;
    return static_cast<std::uint32_t>(ReloadGestureFlag::GameplayPriority)|(blockFire?static_cast<std::uint32_t>(ReloadGestureFlag::BlockFire):0u);
}
}
