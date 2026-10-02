#pragma once
#include <cstddef>
#include <cstdint>

namespace diamond::content_limits {
inline constexpr std::size_t packs=256,worldObjects=512,weaponsPerPack=32,variantsPerWeapon=512;
inline constexpr std::uintmax_t fileBytes=16*1024*1024,packBytes=64*1024*1024,catalogBytes=256*1024*1024;
}
