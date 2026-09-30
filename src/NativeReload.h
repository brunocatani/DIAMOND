#pragma once
#include "Magazine.h"
#include "NativeSound.h"
#include <ROCK/WeaponParts.h>
#include <memory>

namespace diamond {
    // All calls are on ROCK's owner thread. No hooks and no retained native
    // equipped-item pointers: reacquire and match the item for each operation.
    class NativeReload {
    public:
        NativeReload();
        ~NativeReload();
        bool initialize() noexcept;
        bool count(std::uint32_t weapon,std::uint32_t& output) const noexcept;
        bool fill(std::uint32_t weapon,std::uint32_t count) const noexcept;
        bool ejectShell(std::uint32_t weapon) const noexcept;
        bool bindMagazine(const MagazineProfile&,rock::api::OwnerToken,
            const rock::api::weaponparts::ApiV1&,std::uint32_t weapon,std::uint64_t generation,
            std::span<const rock::api::weaponparts::SourceV1>);
        bool startDrop(bool full) noexcept;
        bool dropping() const noexcept;
        float extractionProgress() const noexcept;
        std::uint32_t soundForm(const FormKey&) const noexcept;
        bool playSound(std::uint32_t descriptor,float gain) noexcept;
        bool present(const rock::api::Transform& weaponWorld,bool magazineAbsent,float deltaSeconds) noexcept;
        void payload(bool loaded) noexcept;
        std::uint32_t spawnMagazine(const rock::api::Transform& world) noexcept;
        bool magazinePose(std::uint32_t reference,rock::api::Transform& world) const noexcept;
        bool consumeMagazine(std::uint32_t reference) noexcept;
        void clear() noexcept;
    private:
        bool ready_{};
        NativeSound sound_;
        struct Scene;
        std::unique_ptr<Scene> scene_;
    };
}
