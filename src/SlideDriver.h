#pragma once
#include "SlideMotion.h"
#include <ROCK/Core.h>
#include <ROCK/Hands.h>
#include <ROCK/Animation.h>
#include <ROCK/Grab.h>
#include <ROCK/Input.h>
#include <ROCK/Weapon.h>
#include <ROCK/WeaponParts.h>
#include <PAPER/PhysicalReload.h>
#include <utility>

namespace diamond {
    struct SlideServices {
        rock::api::OwnerToken owner{};
        std::uint64_t paperOwner{};
        const rock::api::weaponparts::Api* parts{};
        const rock::api::hands::Api* hands{};
        const rock::api::weapon::Api* weapon{};
        const rock::api::input::Api* input{};
        const paper::api::physical_reload::Api* paper{};
        bool externalControl{};
        const rock::api::animation::Api* animation{};
        const rock::api::grab::Api* grab{};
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
            std::span<const rock::api::weaponparts::Target> targets) noexcept;
        // The palms are this frame's palm anchors, null when unknown. The palm
        // of a free hand near a folding handle's grab point presents the
        // handle deployed; a hand that grips or holds anything does not.
        SlideUpdate update(const rock::api::core::Snapshot& frame,const rock::api::Transform* leftPalm,const rock::api::Transform* rightPalm);
        SlideUpdate clear() noexcept;
        bool suspend() noexcept {return releaseControl()==0;}
        bool bound() const noexcept {return profile_!=nullptr;}
        const Profile* presentationProfile() const noexcept {return profile_;}
        std::span<const std::uint64_t> presentationTrackKeys() const noexcept {return binding_.trackKeys;}
        std::span<const rock::api::weaponparts::DriveTarget> presentationDrives() const noexcept {return {presentationDrives_.data(),presentationDriveCount_};}
        std::uint32_t weaponForm() const noexcept {return profile_?binding_.weaponForm:0;}
        float progress() const noexcept {return motion_.progress();}
        float boltProgress() const noexcept {return mechanism()==Mechanism::ChargingHandle?boltPull_:motion_.progress();}
        MechanismState savedMechanism() const noexcept {
            if(!profile_||mechanism()==Mechanism::ManualCell)return {};
            return {motion_.progress(),boltProgress(),motion_.manualTarget(),MechanismState::Stored|
                (motion_.closingPath()?MechanismState::Closing:0u)|(fired_?MechanismState::Fired:0u)|
                (notched_?MechanismState::Notched:0u)|(locked_?MechanismState::Locked:0u)|
                (rackLatched_?MechanismState::Racked:0u)|(ejectLatched_?MechanismState::Ejected:0u)};
        }
        bool restoreMechanism(const MechanismState& state) noexcept {
            if(!profile_||mechanism()==Mechanism::ManualCell||!state.valid()||!(state.flags&MechanismState::Stored))return false;
            motion_.restore(*profile_,state);boltPull_=state.bolt;
            locked_=(state.flags&MechanismState::Locked)!=0;notched_=(state.flags&MechanismState::Notched)!=0;
            fired_=(state.flags&MechanismState::Fired)!=0;rackLatched_=(state.flags&MechanismState::Racked)!=0;
            ejectLatched_=(state.flags&MechanismState::Ejected)!=0;rackPending_=ejectPending_=false;
            return true;
        }
        void externalControl(bool value) noexcept {api_.externalControl=value;}
        void lockOpen() noexcept {if(mechanism()==Mechanism::ManualBolt||mechanism()==Mechanism::ManualCell)return;locked_=true;boltPull_=1;if(mechanism()!=Mechanism::ChargingHandle)motion_.holdOpen();}
        void releaseLock() noexcept {locked_=notched_=false;slapFrames_={};}
        bool openBolt() const noexcept {return profile_&&profile_->openBolt;}
        bool firingCycle() const noexcept {return fireSeconds_>=0;}
        bool acceptsSlap() const noexcept {return profile_&&(profile_->hkSlap||profile_->slapClose);}
        bool usesSlap() const noexcept {return profile_&&profile_->hkSlap;}
        bool catchesLastShot() const noexcept {return profile_&&profile_->lastShotHoldOpen;}
        MagazineRelease magazineRelease() const noexcept {return profile_?profile_->magazineRelease:MagazineRelease::Button;}
        bool notched() const noexcept {return notched_;}
        void latchNotch() noexcept {if(!usesSlap())return;notched_=locked_=true;boltPull_=1;motion_.holdOpen();}
        bool slapContact(const rock::api::core::Snapshot&,rock::api::Hand,const rock::api::Transform* palm) noexcept;
        void allowNotch(bool value) noexcept {notchAllowed_=value;}
        void allowManualUnlock(bool value) noexcept {manualUnlock_=value;}
        bool locked() const noexcept {return locked_;}
        bool held() const noexcept {return motion_.held();}
        bool active() const noexcept {return motion_.active()||locked_||boltPull_>0||(mechanism()==Mechanism::Pistol&&drive_);}
        Mechanism mechanism() const noexcept {return profile_?profile_->mechanism:Mechanism::Pistol;}
        void shot() noexcept {fired_=true;if(mechanism()!=Mechanism::ManualBolt&&mechanism()!=Mechanism::Pistol&&(!chamberlessFeed(mechanism())||mechanism()==Mechanism::Revolver||mechanism()==Mechanism::BreakAction))fireSeconds_=0;}
        void cocked() noexcept {fired_=false;}
        void payload(bool loaded,bool feeding) noexcept {payloadLoaded_=loaded;payloadFeeding_=feeding;}
        bool takeEject() noexcept {return std::exchange(ejectPending_,false);}
        rock::api::Hand operatingHand() const noexcept {return motion_.held()?hand_:rock::api::Hand::None;}
        // A magazine has renewed this owner's pose slot. Transfer bookkeeping
        // without clearing the replacement lease during operating release.
        void yieldFingerPose(rock::api::Hand hand) noexcept {if(fingerHand_==hand)fingerHand_=rock::api::Hand::None;}
        bool takeRack() noexcept {return std::exchange(rackPending_,false);}
    private:
        SlideUpdate fail(const char* reason,std::uint32_t status=0) noexcept;
        std::uint32_t releaseControl() noexcept;
        std::uint32_t clearFingers() noexcept;
        bool readHand(const rock::api::core::Snapshot&,rock::api::Hand,rock::api::hands::HandFrame&) const noexcept;
        SlideServices api_;
        const Profile* profile_{};
        SlideBinding binding_;
        std::array<rock::api::weaponparts::DriveTarget,rock::api::weaponparts::kMaxDrives> presentationDrives_{};
        std::uint32_t presentationDriveCount_{};
        SlideMotion motion_;
        rock::api::Hand hand_{rock::api::Hand::None},firing_{rock::api::Hand::None};
        std::uint64_t gripSequence_{},blockedSequence_{},firstDriveFrame_{},lastDriveFrame_{};
        rock::api::Hand blockedHand_{rock::api::Hand::None};
        rock::api::Hand fingerHand_{rock::api::Hand::None};
        bool targets_{},control_{},inputGate_{},drive_{},applied_{},closing_{},cleanupPending_{},clearTargetsPending_{};
        bool locked_{},rackLatched_{},rackPending_{},manualUnlock_{true};
        bool notched_{},notchAllowed_{},notchReleasedGrip_{};
        std::array<Point,2> slapPrevious_{};
        std::array<std::uint64_t,2> slapFrames_{};
        bool fired_{},ejectLatched_{},ejectPending_{},closedReported_{};
        bool payloadLoaded_{true},payloadFeeding_{};
        float boltPull_{},fireSeconds_{-1};
    };
}
