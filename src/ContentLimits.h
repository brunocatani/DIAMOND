#pragma once
#include <cstddef>

namespace diamond::content_limits {
// The expanded AK/AR roster alone adds nearly 400 full/empty magazine forms.
// Keep catalog admission and the held-magazine lookup on the same bounded limit.
inline constexpr std::size_t packs=256,worldObjects=1024,weaponsPerPack=32,variantsPerWeapon=512;
}
