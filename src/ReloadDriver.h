#pragma once
#include "NativeReload.h"
#include "SlideDriver.h"
#include "AmmoState.h"
#include "ReloadSounds.h"
#include <ROCK/Input.h>
#include <ROCK/Animation.h>
#include <ROCK/Grab.h>
#include <ROCK/Storage.h>
#include <ROCK/WeaponParts.h>
#include <ROCK/Touch.h>

namespace diamond {
    struct ReloadServices {
        SlideServices slide;
        const rock::api::input::Api* input{};
        const rock::api::animation::Api* animation{};
        const rock::api::grab::Api* grab{};
        const rock::api::storage::Api* contacts{};
        MagazineAmmo* ammunition{};
        rock::api::OwnerToken magazineOwner{}; // independent WeaponParts point/target set
        const rock::api::touch::Api* authoredHands{};
        const rock::api::collision::Api* ejectionContacts{};
    };
    class ReloadDriver {
    public:
        bool connect(ReloadServices services) noexcept {api_=services;native_.ammunition(services.ammunition);native_.ejectionContacts(services.ejectionContacts,services.slide.owner);return native_.initialize();}
        void recoverPendingDrops() noexcept {native_.recoverPendingDrops();}
        bool ammunitionBound() const noexcept {return native_.ammunitionBound();}
        bool captureForSave(const SlideDriver&) noexcept;
        bool bind(const MagazineProfile&,const SlideBinding&,std::span<const rock::api::weaponparts::Source>,const SoundProfile* sounds=nullptr,bool openBolt=false,Mechanism mechanism=Mechanism::Pistol);
        SlideUpdate update(const rock::api::core::Snapshot&,SlideDriver&,bool pouchGrab=false,
            const rock::api::Transform* leftPalm=nullptr,const rock::api::Transform* rightPalm=nullptr,
            const rock::api::Transform* rawLeftPalm=nullptr,const rock::api::Transform* rawRightPalm=nullptr);
        // Until a queued supply is adopted, ordinary world-magazine posing can
        // handle its actual grab. Only the active insertion path owns the hand.
        bool ownsMagazineHand() const noexcept {return magazineWait_!=rock::api::Status::Ok||insertedHold_||mountedHeld_||withdrawing_||retainedHandoff_||magazine_.carried();}
        bool selectMagazineHand(const rock::api::core::Snapshot&);
        rock::api::Hand supplyHand() const noexcept {return magazineHand_;}
        bool supportsRightMagazine() const noexcept {return profile_&&profile_->rightGrip.hand==rock::api::Hand::Right;}
        bool releaseMagazineForReturn(std::uint32_t reference) noexcept {
            if(reference!=magazineReference_)return true;
            if(magazineCommand_||withdrawing_||mountedHeld_||releasingMagazine_)return false;
            magazineReference_=0;magazine_.dropped();return clearHand();
        }
        bool resolveMagazineAmmo(std::uint32_t reference) noexcept {std::uint32_t rounds{};return native_.magazineRounds(reference,rounds);}
        bool canSupplyMagazine() const noexcept {return profile_&&feedHasRoom()&&native_.hasReserve()&&!ownsMagazineHand()&&!magazineCommand_&&(magazine_.phase()==MagazinePhase::Seated||magazine_.phase()==MagazinePhase::Waiting);}
        bool clear() noexcept;
        bool guardRecovery(const rock::api::core::Snapshot&,
            std::uint32_t weapon,std::uint64_t generation,bool manualCycle);
        bool bound() const noexcept {return profile_!=nullptr;}
        bool chamberless() const noexcept {return chamberlessFeed_;}
        // Loose rounds for the bound magazine and the rounds one drawn magazine takes.
        bool reserve(std::uint32_t& rounds,std::uint32_t& perMagazine) const noexcept {return bound()&&native_.reserveRounds(rounds,perMagazine);}
        // Detachable magazines can be out of the weapon; tube and cylinder feeds cannot.
        bool magazineOut() const noexcept {return bound()&&!feedPresent();}
        WeaponAmmo ammo() const noexcept {
            const bool present=feedPresent();
            return {profile_&&present?lastCount_-(chambered_&&lastCount_?1u:0u):0u,chambered_,present,profile_!=nullptr,native_.capacity()};
        }
    private:
        bool unitLoading() const noexcept {return profile_&&profile_->unitLoading;}
        bool feedPresent() const noexcept {return unitLoading()||magazine_.phase()==MagazinePhase::Seated;}
        bool feedHasRoom() const noexcept {return (!chambers_.count()||chambers_.firstEmpty()<chambers_.count())&&(!unitLoading()||lastCount_-(chambered_&&lastCount_?1u:0u)<native_.capacity());}
        bool updateLoadingParts();
        bool clearLoadingParts() noexcept;
        bool clearHand() noexcept;
        bool clearMagazineDrive() noexcept;
        bool clearAuthoredHand() noexcept;
        bool leaseAuthoredHand(const rock::api::core::Snapshot&,const rock::api::Transform& magazineWorld);
        bool grabHeld(bool validHand) const noexcept;
        bool waitForMagazine(rock::api::Status);
        rock::api::Status updateMagazineCollision();
        bool configureMountedTargets(std::span<const rock::api::weaponparts::Source>);
        bool prepareMountedAcquisition(const rock::api::core::Snapshot&);
        bool clearMountedTargets() noexcept;
        bool reserveMagazineHand(const rock::api::core::Snapshot&);
        bool releaseMagazineReservation() noexcept;
        enum class RetainedGrab { Waiting, Adopted, Failed };
        RetainedGrab adoptRetainedMagazine(const rock::api::core::Snapshot&,const rock::api::Transform& weaponWorld,
            const rock::api::hands::HandFrame&,std::uint32_t reference);
        void traceMagazine(const char* event,bool force=false);
        bool updateMountedMagazine(const rock::api::core::Snapshot&,const rock::api::Transform&,const rock::api::hands::HandFrame&,bool,const rock::api::Transform*);
        bool handPose(const rock::api::core::Snapshot&,const rock::api::Transform&);
        bool updateMagazine(const rock::api::core::Snapshot&,const rock::api::Transform&,const rock::api::hands::HandFrame&,bool handValid,bool pouchGrab);
        SlideUpdate fail(const char*,SlideDriver&,std::uint32_t status=0) noexcept;
        void soundEvent(SoundTrigger) noexcept;
        void soundCross(SoundTrigger,float before,float after) noexcept;
        void soundPlay(std::size_t) noexcept;
        ReloadServices api_;
        NativeReload native_;
        MagazineMotion magazine_;
        const MagazineProfile* profile_{};
        ChamberFeed chambers_;
        std::vector<MagazineProfile> chamberProfiles_; // Prepared during binding; no per-frame profile allocation.
        unsigned loadingChamber_{};
        const SoundProfile* sounds_{};
        SoundCueGate soundGate_;
        std::array<std::uint32_t,64> soundForms_{};
        std::uint64_t soundFailures_{};
        bool dryArmed_{};
        float soundInsertion_{};
        SlideBinding binding_;
        std::array<std::uint64_t,2> magazineSources_{};
        std::array<std::uint64_t,14> parkedMagazineSources_{};
        std::size_t parkedMagazineCount_{};
        bool spareWithoutBody_{}; // Logged once per binding.
        bool magazineCollisionLease_{};
        std::uint32_t lastCount_{};
        std::uint64_t lastTapSequence_{};
        std::uint32_t magazineReference_{};
        std::uint64_t magazineCommand_{};
        bool releasingMagazine_{},targetLease_{},contactLease_{};
        bool inputLease_{},paperLease_{},handLease_{};
        bool spentCase_{},cycleArmed_{};
        bool restoreCatch_{},openBolt_{},chamberlessFeed_{},openingFeedAccess_{},loadingAccessOpen_{};
        MechanismState restoreMechanism_;
        bool firingBlocked(const SlideDriver&) const noexcept;
        rock::api::Hand magazineHand_{rock::api::Hand::Left},inputHand_{rock::api::Hand::None};
        bool inputSeen_{},emptyLatched_{},chambered_{},feedOnClose_{},inserted_{},manualLock_{};
        std::array<rock::api::weaponparts::Target,rock::api::weaponparts::kMaxTargets> mountedTargets_{};
        std::uint32_t mountedTargetCount_{},cooldownReference_{};
        bool mountedTargetsActive_{},mountedHeld_{},withdrawing_{},retainedHandoff_{},abandonHandoff_{},abandonRelease_{},reservationLease_{};
        bool insertedHold_{},authoredHandLease_{};
        rock::api::Status magazineWait_{rock::api::Status::Ok};
        bool paperWaiting_{};
        std::array<std::uint64_t,16> loadingSources_{};
        float loadingProgress_{-1};
        bool loadingDriveActive_{};
        Point withdrawalStart_{};
        Point mountedOrigin_{};
        bool mountedOriginValid_{};
        std::array<bool,2> mountedInputSeen_{},mountedInputHeld_{},mountedHandFree_{};
        rock::api::Hand mountedAdmissionHand_{rock::api::Hand::None};
        std::uint64_t mountedAdmissionFrame_{};
        float mountedPullDistance_{};
        float withdrawalDistance_{},handoffSeconds_{},captureCooldown_{};
        // Bounded evidence for the installed-grip -> loose-reference handoff.
        // Compare completed presentation only with its exact request frame.
        struct PoseWitness {
            rock::api::core::Snapshot frame;
            rock::api::Hand hand{rock::api::Hand::None};
            rock::api::Transform requested,weaponWorld;
        };
        std::array<PoseWitness,2> poseWitnesses_{};
        rock::api::core::Snapshot traceFrame_;
        rock::api::Transform traceWeaponWorld_;
        bool traceActive_{};
        unsigned traceSamples_{};
        float traceElapsed_{};
    };
}
