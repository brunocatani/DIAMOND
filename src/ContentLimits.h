#pragma once
#include <cstddef>
#include <cstdint>

namespace diamond::content_limits {
inline constexpr std::size_t packs=256,worldObjects=512,weaponsPerPack=32,variantsPerWeapon=512;
inline constexpr std::uintmax_t packBytes=64*1024*1024,catalogBytes=256*1024*1024;
// A weapon with many native bolt/receiver/magazine configurations can place
// most of its motion in one profile. The aggregate pack/catalog budgets still
// apply; dividing the same content among files must not decide admissibility.
inline constexpr std::uintmax_t fileBytes=packBytes;
}
