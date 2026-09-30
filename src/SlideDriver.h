#pragma once
#include "SlideMotion.h"
#include <ROCK/Core.h>
#include <ROCK/Hands.h>
#include <ROCK/Input.h>
#include <ROCK/Weapon.h>
#include <ROCK/WeaponParts.h>
#include <PAPERPhysicalReloadApi.h>
#include <utility>

namespace diamond {
    struct SlideServices {
        rock::api::OwnerToken owner{};
        std::uint64_t paperOwner{};
        const rock::api::weaponparts::ApiV1* parts{};
        const rock::api::hands::ApiV1* hands{};
        const rock::api::weapon::ApiV1* weapon{};
        const rock::api::input::ApiV1* input{};
        const paper::physical_reload::ApiV1* paper{};
        bool externalControl{};
    };
    struct SlideBinding {
        std::uint64_t generation{},anchorKey{};
        std::uint32_t weaponForm{};
        std::array<std::uint64_t,64> trackKeys{};
    };
    enum class SlideEvent {None,Grabbed,Released,Returned,Cancelled,Failed,DrivesApplied};
    struct SlideUpdate {
        SlideEvent event{};
        const char* reason{};
        std::uint32_t status{};
        float progress{},peak{};
    };
    // Owner-thread only. Tables/profile are process/session-lived borrowed
    // values; all engine identities remain provider-issued generation keys.
    class SlideDriver {
    public:
        void connect(SlideServices services) noexcept {api_=services;}
        rock::api::Status bind(const Profile& profile,const SlideBinding& binding,
            std::span<const rock::api::weaponparts::WeaponPartTargetV1> targets) noexcept;
        SlideUpdate update(const rock::api::core::SnapshotV1& frame,const paper::api::PaperRuntimeStateV1& paperState);
        SlideUpdate clear() noexcept;
        bool bound() const noexcept {return profile_!=nullptr;}
        float progress() const noexcept {return motion_.progress();}
        void externalControl(bool value) noexcept {api_.externalControl=value;}
        void lockOpen() noexcept {locked_=true;motion_.holdOpen();}
        void releaseLock() noexcept {locked_=false;}
        void allowManualUnlock(bool value) noexcept {manualUnlock_=value;}
        bool locked() const noexcept {return locked_;}
        bool held() const noexcept {return motion_.held();}
        bool active() const noexcept {return motion_.active()||drive_;}
        bool takeRack() noexcept {return std::exchange(rackPending_,false);}
    private:
        SlideUpdate fail(const char* reason,std::uint32_t status=0) noexcept;
        std::uint32_t releaseControl() noexcept;
        bool readHand(const rock::api::core::SnapshotV1&,rock::api::Hand,rock::api::hands::HandFrameV1&) const noexcept;
        SlideServices api_;
        const Profile* profile_{};
        SlideBinding binding_;
        SlideMotion motion_;
        rock::api::Hand hand_{rock::api::Hand::None},firing_{rock::api::Hand::None};
        std::uint64_t gripSequence_{},blockedSequence_{},firstDriveFrame_{},lastDriveFrame_{};
        rock::api::Hand blockedHand_{rock::api::Hand::None};
        bool targets_{},control_{},inputGate_{},drive_{},applied_{},closing_{},cleanupPending_{},clearTargetsPending_{};
        bool locked_{},rackLatched_{},rackPending_{},manualUnlock_{true};
    };
}
