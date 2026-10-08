#pragma once
#include <cstdint>
namespace diamond::reserve {
bool install();
std::uint32_t currentAmmo() noexcept;
std::uint32_t count(std::uint32_t ammo) noexcept;
bool take(std::uint32_t ammo,std::uint32_t amount) noexcept;
bool give(std::uint32_t ammo,std::uint32_t amount) noexcept;
void renew(std::uint32_t weapon) noexcept;
void clear() noexcept;
}
