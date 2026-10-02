#pragma once
#include <cstdint>
namespace diamond {
struct WeaponAmmo {std::uint32_t magazine{};bool chambered{},magazinePresent{},active{};std::uint32_t capacity{};};
}
