#pragma once
#include <array>
#include <cstdint>
namespace RE {class NiAVObject;}
namespace diamond {
// Same owner thread as NativeReload. Engine-held audio node references never
// escape through this interface; only this player's numeric sound handles live.
class NativeSound {
public:
    bool initialize() noexcept;
    bool play(std::uint32_t descriptor,RE::NiAVObject* node,float volume) noexcept;
    void clear() noexcept;
private:
    struct Handle {std::uint32_t id{0xffffffffu};std::uint8_t flags{},state{};std::uint16_t padding{};};
    static_assert(sizeof(Handle)==8);
    std::array<Handle,32> handles_{};
    std::size_t next_{};
    bool ready_{};
};
}
