#include "ReloadDriver.h"
#include <algorithm>
#include <spdlog/spdlog.h>

namespace diamond {
using namespace rock::api;
namespace {
bool cleared(Status s){return s==Status::Ok||s==Status::OwnerNotRegistered||s==Status::OwnerRevoked;}
bool handMatches(const hands::HandFrameV1& h,const core::SnapshotV1& f) {
    return (h.flags&1)&&h.frameIndex==f.frameIndex&&h.worldGeneration==f.worldGeneration&&h.skeletonGeneration==f.skeletonGeneration&&h.providerGeneration==f.providerGeneration&&validTransform(h.transform);
}
}
bool ReloadDriver::bind(const MagazineProfile& profile,const SlideBinding& binding,std::span<const weaponparts::SourceV1> sources) {
    if(!clear())return false;
    std::uint32_t count{};
    if(!native_.count(binding.weaponForm,count)||!native_.bindMagazine(profile,api_.slide.owner,*api_.slide.parts,binding.weaponForm,binding.generation,sources))return false;
    profile_=&profile;binding_=binding;lastCount_=count;chambered_=count>0;
    spdlog::info("Reload ready: capacity={} grip={} magazine={:06X}; X eject, left-hand insertion, X/rack release",profile.capacity,profile.gripId,profile.record.localId);
    return true;
}
bool ReloadDriver::clearHand() noexcept {
    const auto owner=api_.slide.owner;
    if(handLease_&&cleared(api_.animation->clearHandVisualAuthorityV1(owner,Hand::Left)))handLease_=false;
    if(reservation_&&cleared(api_.grab->releaseOffhandReservationV1(owner)))reservation_=false;
    if(leftGate_&&cleared(api_.input->v1_1.v1.clearHandInputSuppressionV1(owner,Hand::Left)))leftGate_=false;
    return !handLease_&&!reservation_&&!leftGate_;
}
bool ReloadDriver::clear() noexcept {
    profile_=nullptr;native_.clear();magazine_.reset();
    bool ok=clearHand();
    if(rightGate_&&cleared(api_.input->v1_1.v1.clearHandInputSuppressionV1(api_.slide.owner,Hand::Right)))rightGate_=false;
    if(inputLease_&&cleared(api_.input->clearReloadInput(api_.slide.owner)))inputLease_=false;
    if(paperLease_) {
        const auto status=api_.slide.paper->clear(api_.slide.paperOwner);
        if(status==paper::api::PaperResultV1::Ok||status==paper::api::PaperResultV1::UnknownOwner)paperLease_=false;
    }
    pressSequence_=0;inputSeen_=emptyLatched_=chambered_=feedOnClose_=inserted_=false;
    return ok&&!rightGate_&&!inputLease_&&!paperLease_;
}
bool ReloadDriver::gate(const core::SnapshotV1& frame,Hand hand,std::uint32_t flags) noexcept {
    input::HandInputSuppressionRequestV1 request;request.hand=hand;request.flags=flags;request.leaseFrames=2;
    request.worldGeneration=frame.worldGeneration;request.skeletonGeneration=frame.skeletonGeneration;request.providerGeneration=frame.providerGeneration;
    if(api_.input->v1_1.v1.setHandInputSuppressionV1(api_.slide.owner,&request)!=Status::Ok)return false;
    (hand==Hand::Left?leftGate_:rightGate_)=true;return true;
}
bool ReloadDriver::handPose(const core::SnapshotV1& frame,const Transform& magazineWorld) {
    grab::OffhandReservationRequestV1 reserve;reserve.reservation=grab::OffhandReservation::ReloadPoseOverride;reserve.leaseFrames=2;
    reserve.worldGeneration=frame.worldGeneration;reserve.skeletonGeneration=frame.skeletonGeneration;reserve.providerGeneration=frame.providerGeneration;
    const auto status=reservation_?api_.grab->renewOffhandReservationV1(api_.slide.owner,&reserve):api_.grab->acquireOffhandReservationV1(api_.slide.owner,&reserve);
    if(status!=Status::Ok)return false;reservation_=true;
    constexpr auto block=static_cast<std::uint32_t>(input::HandInputSuppressionFlagV1::SuppressNormalGrabPress)|
        static_cast<std::uint32_t>(input::HandInputSuppressionFlagV1::SuppressGameplayCandidates)|
        static_cast<std::uint32_t>(input::HandInputSuppressionFlagV1::SuppressGrenadeQuickDraw)|
        static_cast<std::uint32_t>(input::HandInputSuppressionFlagV1::SuppressHeldWeaponTriggerEquip);
    if(!gate(frame,Hand::Left,block))return false;
    animation::HandVisualAuthorityRequestV1 pose;pose.hand=Hand::Left;pose.flags=3;pose.priority=100;
    pose.fingerLocalTransformMask=32767;pose.worldTransform=compose(magazineWorld,profile_->handInMagazine);
    std::copy(profile_->fingers.begin(),profile_->fingers.end(),pose.fingerLocalTransforms);
    pose.leaseFrames=2;pose.worldGeneration=frame.worldGeneration;pose.skeletonGeneration=frame.skeletonGeneration;pose.providerGeneration=frame.providerGeneration;
    if(api_.animation->setHandVisualAuthorityV1(api_.slide.owner,&pose)!=Status::Ok)return false;
    handLease_=true;return true;
}
SlideUpdate ReloadDriver::fail(const char* reason,SlideDriver& slide) noexcept {
    slide.clear();clear();slide.externalControl(false);
    return {SlideEvent::Failed,reason};
}
SlideUpdate ReloadDriver::update(const core::SnapshotV1& frame,const paper::api::PaperRuntimeStateV1& paperState,SlideDriver& slide) {
    if(!profile_)return slide.update(frame,paperState);
    Hand firing{};
    if(api_.slide.weapon->getPrimaryHandV1(api_.slide.owner,&firing)!=Status::Ok||firing!=Hand::Right)
        return fail("left-hand magazine test requires Glock in right hand",slide);
    paper::physical_reload::Request request;request.weaponFormId=binding_.weaponForm;request.weaponGenerationKey=binding_.generation;
    request.observedFrame=paperState.frameIndex;request.worldGeneration=frame.worldGeneration;request.skeletonGeneration=frame.skeletonGeneration;
    request.rockProviderGeneration=frame.providerGeneration;request.paperProviderGeneration=paperState.paperProviderGeneration;
    if(api_.slide.paper->acquire(api_.slide.paperOwner,&request)!=paper::api::PaperResultV1::Ok)return fail("PAPER declined physical reload session",slide);
    paperLease_=true;
    input::v1_2::ReloadInputRequest capture;capture.weaponFormId=binding_.weaponForm;capture.weaponGenerationKey=binding_.generation;
    if(api_.input->v1_1.v1.getSample(api_.slide.owner,&capture.sample)!=Status::Ok||api_.input->setReloadInput(api_.slide.owner,&capture)!=Status::Ok)
        return fail("X reload input lease unavailable",slide);
    inputLease_=true;input::v1_2::ReloadInputState button;
    if(api_.input->getReloadInput(api_.slide.owner,&button)!=Status::Ok||!button.active||button.owner!=api_.slide.owner)return fail("X reload input lease lost",slide);
    bool pressed=inputSeen_&&button.pressSequence!=pressSequence_;pressSequence_=button.pressSequence;inputSeen_=true;
    std::uint32_t count{};
    if(!native_.count(binding_.weaponForm,count))return fail("native equipped ammunition unavailable",slide);
    if(count<lastCount_)chambered_=count>0;
    lastCount_=count;
    if(magazine_.phase()==MagazinePhase::Seated&&count==0&&!emptyLatched_) {
        slide.lockOpen();emptyLatched_=true;chambered_=false;feedOnClose_=false;
        spdlog::info("Reload: empty magazine; full slide/barrel group locked open");
    }
    if(pressed&&!slide.held()) {
        if(inserted_&&slide.locked()&&magazine_.phase()==MagazinePhase::Seated) {
            slide.releaseLock();feedOnClose_=true;spdlog::info("Reload: X slide release");
        }else if(magazine_.phase()==MagazinePhase::Seated) {
            if(!native_.fill(binding_.weaponForm,0))return fail("native magazine removal count failed",slide);
            magazine_.eject();chambered_=false;feedOnClose_=false;inserted_=false;lastCount_=0;
            spdlog::info("Reload: X magazine removed; waiting for free left hand");
        }
    }
    weaponparts::SourcePoseV1 anchor;
    if(api_.slide.parts->querySourcePose(api_.slide.owner,binding_.generation,binding_.anchorKey,&anchor)!=Status::Ok||!validTransform(anchor.world))return fail("magazine weapon frame unavailable",slide);
    hands::HandFrameV1 hand;
    const bool handValid=api_.slide.hands->getHandFrameV1(api_.slide.owner,Hand::Left,&hand)==Status::Ok&&handMatches(hand,frame);
    if(magazine_.phase()==MagazinePhase::Waiting&&handValid) {
        grab::HandInteractionStateV1 state;
        constexpr auto occupied=(1u<<3)|(1u<<4)|(1u<<5)|(1u<<6)|(1u<<7)|(1u<<13)|(1u<<14)|(1u<<22)|(1u<<23);
        if(api_.grab->getHandInteractionStateV1(api_.slide.owner,Hand::Left,&state)==Status::Ok&&(state.flags&1)&&
            state.worldGeneration==frame.worldGeneration&&state.skeletonGeneration==frame.skeletonGeneration&&state.providerGeneration==frame.providerGeneration&&
            state.frameIndex<=frame.frameIndex&&frame.frameIndex-state.frameIndex<=1&&!(state.flags&occupied)&&state.heldBodyCount==0&&
            (state.phase==grab::HandInteractionPhaseV1::Idle||state.phase==grab::HandInteractionPhaseV1::Touching)) {
            magazine_.supply(*profile_,compose(inverse(anchor.world),hand.transform));
            spdlog::info("Reload: matching full magazine supplied to left hand");
        }
    }
    if(magazine_.carried()) {
        if(!handValid)return fail("raw left hand unavailable while carrying magazine",slide);
        const auto previous=magazine_.phase();magazine_.move(*profile_,compose(inverse(anchor.world),hand.transform));
        if(previous!=magazine_.phase())spdlog::info("Reload: magazine phase {} -> {}",static_cast<unsigned>(previous),static_cast<unsigned>(magazine_.phase()));
        if(magazine_.phase()==MagazinePhase::Seating) {
            if(!native_.fill(binding_.weaponForm,profile_->capacity))return fail("native full refill on seating failed",slide);
            magazine_.seat();inserted_=true;emptyLatched_=false;chambered_=false;lastCount_=profile_->capacity;
            if(!clearHand())return fail("left-hand lease cleanup after seating failed",slide);
            spdlog::info("Reload: magazine seated; native rounds={}; rack or release slide",profile_->capacity);
        }else if(!handPose(frame,compose(anchor.world,magazine_.pose())))return fail("saved left-hand pose/reservation rejected",slide);
    }
    const bool wasLocked=slide.locked();
    auto update=slide.update(frame,paperState);
    if(update.event==SlideEvent::Failed){auto failure=fail(update.reason,slide);failure.status=update.status;return failure;}
    if(!slide.bound())return fail("slide control interrupted physical reload",slide);
    if(slide.takeRack()) {
        if(chambered_) {
            if(!native_.count(binding_.weaponForm,count)||!count||!native_.ejectShell(binding_.weaponForm)||!native_.fill(binding_.weaponForm,count-1))return fail("manual rack shell ejection failed",slide);
            lastCount_=count-1;chambered_=false;
            spdlog::info("Reload: manual rack emitted native casing; rounds={}",lastCount_);
        }
        feedOnClose_=magazine_.phase()==MagazinePhase::Seated&&lastCount_>0;
    }
    if(wasLocked&&!slide.locked()&&magazine_.phase()==MagazinePhase::Seated&&lastCount_>0){feedOnClose_=true;spdlog::info("Reload: manual pull released slide catch");}
    if(update.event==SlideEvent::Returned&&feedOnClose_){chambered_=true;feedOnClose_=false;inserted_=false;spdlog::info("Reload: slide closed; firing enabled");}
    if(!native_.present(compose(anchor.world,magazine_.pose()),magazine_.phase()!=MagazinePhase::Seated,magazine_.carried()))return fail("magazine visual scene changed",slide);
    if(!chambered_||magazine_.phase()!=MagazinePhase::Seated||slide.active()) {
        if(!gate(frame,Hand::Right,static_cast<std::uint32_t>(input::HandInputSuppressionFlagV1::SuppressOpenVrGameInput)))return fail("physical reload firing gate rejected",slide);
    }else if(rightGate_) {
        if(!cleared(api_.input->v1_1.v1.clearHandInputSuppressionV1(api_.slide.owner,Hand::Right)))return fail("physical reload firing gate cleanup failed",slide);
        rightGate_=false;
    }
    return update;
}
}
