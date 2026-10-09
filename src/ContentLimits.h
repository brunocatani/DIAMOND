#pragma once
#include <cstddef>
#include <cstdint>

namespace diamond::content_limits {
// The expanded AK/AR roster alone adds nearly 400 full/empty magazine forms.
// Keep catalog admission and the held-magazine lookup on the same bounded limit.
inline constexpr std::size_t packs=256,worldObjects=1024,weaponsPerPack=32,variantsPerWeapon=512;
// Source-group exports now exceed 256 MiB in aggregate. Keep the per-pack
// safety bound, but allow the installed roster without starving later packs
// (including Glock) solely because discovery sorts their names last.
inline constexpr std::uintmax_t packBytes=64*1024*1024,catalogBytes=1024*1024*1024;
// A weapon with many native bolt/receiver/magazine configurations can place
// most of its motion in one profile. The aggregate pack/catalog budgets still
// apply; dividing the same content among files must not decide admissibility.
inline constexpr std::uintmax_t fileBytes=packBytes;
}
