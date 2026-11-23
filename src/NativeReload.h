#pragma once
#include <ROCK/Collision.h>
#include <ROCK/Core.h>
#include "Magazine.h"
#include "NativeSound.h"
#include "MagazineAmmo.h"
#include "ChamberEjection.h"
#include <ROCK/WeaponParts.h>
#include <memory>

namespace diamond {
    // Native mutations are on ROCK's owner thread. F4SE PreSave may read the
    // exact bound count after draining/pausing that frame owner. Reacquire the
    // equipped item each time; never retain native equipped-item pointers.
    class NativeReload {
    public:
        NativeReload();
        ~NativeReload();
        bool initialize() noexcept;
        void ammunition(MagazineAmmo* value) noexcept {ammo_=value;}
        bool bindAmmunition(std::uint32_t loaded,InstalledMagazine& restored) noexcept;
        bool saveAmmunition(std::uint32_t rounds,std::uint32_t flags,const MechanismState&) noexcept;
        bool ammunitionBound() const noexcept;
        bool countForSave(std::uint32_t& count) const noexcept;
        void capturePresentation(const Profile&,std::span<const std::uint64_t> trackKeys,std::span<const rock::api::weaponparts::DriveTarget> drives) noexcept;
        bool magazineRounds(std::uint32_t reference,std::uint32_t& rounds) noexcept;
        void recoverPendingDrops() noexcept;
        static bool worldRounds(MagazineAmmo&,std::uint32_t reference,std::uint32_t full,std::uint32_t empty,std::uint32_t capacity,std::uint32_t& rounds) noexcept;
        // A loose magazine's rounds and recorded ammunition without recording it.
        static bool peekRounds(const MagazineAmmo&,std::uint32_t reference,std::uint32_t full,std::uint32_t empty,std::uint32_t capacity,
            std::uint32_t& rounds,std::uint32_t& ammoForm) noexcept;
        // The player's loose rounds of the bound magazine's ammunition, and
        // the rounds one magazine drawn from the pouch takes.
        bool reserveRounds(std::uint32_t& rounds,std::uint32_t& perMagazine) const noexcept;
        static bool worldMagazine(std::uint32_t reference,std::uint32_t& base,rock::api::Transform& world,Point& center,float& radius) noexcept;
        static bool expireEmptyMagazine(MagazineAmmo&,std::uint32_t reference) noexcept;
        // The equipped slot-0 item's identity, without giving it an inventory ID.
        // Scans the inventory: call once per equipped item, not every frame.
        static WeaponMagazineKey equippedKey(std::uint32_t weapon) noexcept;
        bool count(std::uint32_t weapon,std::uint32_t& output) const noexcept;
        bool fill(std::uint32_t weapon,std::uint32_t count) const noexcept;
        bool ejectChamber(std::uint32_t weapon,ChamberEjection,const ChamberEjectionPlacement* origin=nullptr) const noexcept;
        [[nodiscard]] std::uint32_t liveCapacity(std::uint32_t weapon) const noexcept;
        [[nodiscard]] std::uint32_t capacity() const noexcept;
        bool bindMagazine(const MagazineProfile&,Mechanism,rock::api::OwnerToken,
            const rock::api::weaponparts::Api&,std::uint32_t weapon,std::uint64_t generation,
            std::span<const rock::api::weaponparts::Source>);
        void ejectionContacts(const rock::api::collision::Api* api,rock::api::OwnerToken owner) noexcept {ejectionApi_=api;ejectionOwner_=owner;}
        void ejectionFrame(const rock::api::core::Snapshot& frame) noexcept {ejectionKey_.worldGeneration=frame.sample.worldGeneration;ejectionKey_.skeletonGeneration=frame.sample.skeletonGeneration;ejectionKey_.providerGeneration=frame.sample.providerGeneration;}
        bool startDrop(std::uint32_t rounds) noexcept;
        bool retainDrop(float distance,bool held) noexcept;
        std::uint32_t extractedReference() const noexcept;
        bool dropping() const noexcept;
        float extractionProgress() const noexcept;
        std::uint32_t soundForm(const FormKey&) const noexcept;
        bool playSound(std::uint32_t descriptor,float gain) noexcept;
        bool present(const rock::api::Transform& weaponWorld,bool magazineAbsent,float deltaSeconds) noexcept;
        void payload(bool loaded) noexcept;
        void showChambers(const ChamberFeed&) noexcept;
        bool hasReserve() const noexcept;
        bool returnChamberSurplus(std::uint32_t count) const noexcept;
        std::uint32_t spawnMagazine(const rock::api::Transform& world) noexcept;
        bool magazinePose(std::uint32_t reference,rock::api::Transform& world) const noexcept;
        bool consumeMagazine(std::uint32_t reference) noexcept;
        void clear() noexcept;
    private:
        bool compatibleObjectForms(std::uint32_t reference,std::uint32_t& full,std::uint32_t& empty) const noexcept;
        bool ready_{};
        bool capacityLayout_{}; // live instance capacity reads verified
        const rock::api::collision::Api* ejectionApi_{};
        rock::api::OwnerToken ejectionOwner_{};
        rock::api::ReferenceKey ejectionKey_{};
        MagazineAmmo* ammo_{}; // Runtime owns it; frame/serialization lock held by caller.
        NativeSound sound_;
        struct Scene;
        std::unique_ptr<Scene> scene_;
    };
}
