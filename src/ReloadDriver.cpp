#include "AuthoredGripPriority.h"
#include "RockAccess.h"
#include "ReloadDriver.h"
#include "Admission.h"
#include "AmmoPouch.h"
#include <algorithm>
#include <limits>
#include <cmath>
#include <spdlog/spdlog.h>

namespace diamond {
using namespace rock::api;
namespace {
bool cleared(Status s){return s==Status::Ok||s==Status::OwnerNotRegistered||s==Status::OwnerRevoked;}
bool retryMagazine(Status s){return s==Status::TargetUnavailable||s==Status::GenerationMismatch||s==Status::NotReady||s==Status::Busy;}
bool handMatches(const hands::HandFrame& h,const core::Snapshot& f) {
    return (h.flags&1)&&h.sample.frameIndex==f.sample.frameIndex&&h.sample.worldGeneration==f.sample.worldGeneration&&h.sample.skeletonGeneration==f.sample.skeletonGeneration&&h.sample.providerGeneration==f.sample.providerGeneration&&validTransform(h.transform);
}
bool handoffAvailable(const grab::HandInteractionState& h,const core::Snapshot& f,Hand side) {
    constexpr auto occupied=(1u<<5)|(1u<<6)|(1u<<7)|(1u<<8)|(1u<<10)|(1u<<12)|(1u<<13)|(1u<<14)|(1u<<22)|(1u<<23);
    // ROCK permits ForceGrab from SelectedClose/SelectedFar. Those snapshots
    // have LooseObject set even though no object is held; a pouch's stricter
    // idle-only supply test would strand the handoff next to its own magazine.
    return h.hand==side&&(h.flags&1)&&!(h.flags&occupied)&&!h.heldBodyCount&&
        (h.phase==grab::HandInteractionPhase::Idle||h.phase==grab::HandInteractionPhase::Touching||h.phase==grab::HandInteractionPhase::Selecting)&&
        h.worldGeneration==f.sample.worldGeneration&&h.skeletonGeneration==f.sample.skeletonGeneration&&h.providerGeneration==f.sample.providerGeneration&&
        h.frameIndex<=f.sample.frameIndex&&f.sample.frameIndex-h.frameIndex<=1;
}
}
bool ReloadDriver::bind(const MagazineProfile& profile,const SlideBinding& binding,std::span<const weaponparts::Source> sources,const SoundProfile* sounds,bool openBolt,Mechanism mechanism) {
    if(!clear())return false;
    magazineSources_[0]=resolveSource(profile.fullPath,binding.weaponForm,binding.generation,sources);
    magazineSources_[1]=profile.sharedBody?magazineSources_[0]:resolveSource(profile.emptyPath,binding.weaponForm,binding.generation,sources);
    if(!magazineSources_[0]||!magazineSources_[1]) {
        spdlog::warn("Magazine source binding failed: weapon={:08X} magazine={:06X} full={} empty={} paths='{}'/'{}'",
            binding.weaponForm,profile.record.localId,magazineSources_[0],magazineSources_[1],profile.fullPath,profile.emptyPath);return false;
    }
    parkedMagazineCount_=0;
    if(profile.parkedMagazinePaths.size()>parkedMagazineSources_.size())return false;
    for(const auto& path:profile.parkedMagazinePaths) {
        bool absent{};const auto key=resolveSource(path,binding.weaponForm,binding.generation,sources,&absent);
        if(!key&&!absent){spdlog::warn("Magazine spare binding failed: weapon={:08X} path='{}' ambiguous or wrong hierarchy",binding.weaponForm,path);return false;}
        if(key)parkedMagazineSources_[parkedMagazineCount_++]=key;
    }
    std::uint32_t count{};
    if(!native_.count(binding.weaponForm,count)||!native_.bindMagazine(profile,mechanism,api_.slide.owner,*api_.slide.parts,binding.weaponForm,binding.generation,sources))return false;
    InstalledMagazine stored;
    if(!native_.bindAmmunition(count,stored))return false;
    profile_=&profile;binding_=binding;lastCount_=stored.loaded();chambered_=(stored.flags&Chamber)!=0;
    spentCase_=(stored.flags&SpentCase)!=0;manualLock_=(stored.flags&ManualCatch)!=0;inserted_=(stored.flags&NeedsCycle)!=0;
    restoreCatch_=(stored.flags&CatchOpen)!=0;restoreMechanism_=stored.mechanism;openBolt_=openBolt;openingFeedAccess_=openingFeedAccess(mechanism);chamberlessFeed_=chamberlessFeed(mechanism);
    if(chamberlessFeed_){chambered_=spentCase_=inserted_=restoreCatch_=false;}
    if(!profile.chambers.empty()) {
        if(!chambers_.initialize(static_cast<unsigned>(profile.chambers.size()),lastCount_,stored.flags)) {
            spdlog::warn("Chamber state cannot match physical ports: rounds={} ports={}",lastCount_,profile.chambers.size());clear();return false;
        }
        chamberProfiles_.reserve(profile.chambers.size());
        for(unsigned i=0;i<profile.chambers.size();++i)chamberProfiles_.push_back(chamberLoadingProfile(profile,i));
        loadingChamber_=std::min(chambers_.firstEmpty(),chambers_.count()-1);profile_=&chamberProfiles_[loadingChamber_];
    }
    if(mechanism==Mechanism::ManualCell){manualLock_=false;restoreMechanism_={};}
    // First binding starts from the native ready count. An open action has
    // no reserved chamber round: retain the total in its magazine instead.
    if(openBolt_){
        if(chambered_&&(stored.flags&Installed)&&lastCount_<=native_.capacity()){restoreCatch_=true;chambered_=false;}
        else if(chambered_)restoreCatch_=false; // Preserve an existing +1 until the first manual extraction.
        spentCase_=false;
    }
    if(profile.unitLoading||!(stored.flags&Installed))magazine_.eject();
    if(api_.magazineOwner&&!profile.unitLoading&&!configureMountedTargets(sources)) {
        spdlog::warn("Installed magazine grip has no valid collider set: weapon={:08X} magazine={:06X} source={} path={}",binding.weaponForm,profile.record.localId,magazineSources_[0],profile.fullPath);
        clear();return false;
    }
    loadingSources_={};
    if(profile.loadingParts.size()>loadingSources_.size()){clear();return false;}
    for(std::size_t i=0;i<profile.loadingParts.size();++i)
        loadingSources_[i]=resolveSource(profile.loadingParts[i].path,binding.weaponForm,binding.generation,sources);
    sounds_=sounds;
    if(sounds_)for(std::size_t i=0;i<sounds_->cues.size();++i)if(sounds_->cues[i].enabled){
        soundForms_[i]=native_.soundForm(sounds_->cues[i].descriptor);
        if(!soundForms_[i])spdlog::warn("Reload sound descriptor unavailable: {} {}:{:06X}",sounds_->cues[i].id,sounds_->cues[i].descriptor.plugin,sounds_->cues[i].descriptor.localId);
    }
    spdlog::info("Reload ready: capacity={} loaded={} grip={} magazine={:06X}; {}",native_.capacity(),count,profile.gripId,profile.record.localId,openingFeedAccess_?"opening access ejects load; reload tap has no action":chamberlessFeed_?"manual load extraction; insertion restores charge":"template magazine release, physical-hand insertion");
    return true;
}
bool ReloadDriver::clearLoadingParts() noexcept {
    if(loadingDriveActive_&&cleared(api_.slide.parts->clearDriveTargets(api_.magazineOwner,kReloadWeaponSlot)))loadingDriveActive_=false;
    return !loadingDriveActive_;
}
bool ReloadDriver::updateLoadingParts(){
    if(!unitLoading()||loadingProgress_<0)return clearLoadingParts();
    std::array<weaponparts::DriveTarget,16> targets{};unsigned count=0;
    for(std::size_t i=0;i<profile_->loadingParts.size();++i){
        if(!loadingSources_[i])continue;
        const auto& keys=profile_->loadingParts[i].motion;const auto u=std::clamp(loadingProgress_,0.f,1.f);
        auto last=std::lower_bound(keys.begin(),keys.end(),u,[](const auto& key,float p){return key.progress<p;});
        if(last==keys.end())last=keys.end()-1;const auto first=last==keys.begin()?last:last-1;
        const auto span=last->progress-first->progress;
        auto& target=targets[count++];target.flags=static_cast<unsigned>(weaponparts::TargetFlag::MatchSourceKey);
        target.weaponGenerationKey=binding_.generation;target.sourceKey=loadingSources_[i];target.groupId=2;target.priority=100;target.leaseFrames=2;
        target.targetTransform=transform(interpolate(first->delta,last->delta,span>0?(u-first->progress)/span:0));
    }
    if(!count)return clearLoadingParts();
    if(api_.slide.parts->setDriveTargets(api_.magazineOwner,kReloadWeaponSlot,targets.data(),count)!=Status::Ok)return false;
    loadingDriveActive_=true;return true;
}
bool ReloadDriver::clearHand() noexcept {
    const auto owner=api_.slide.owner;
    if(handLease_&&cleared(api_.animation->clearHandVisualAuthority(owner,magazineHand_)))handLease_=false;
    const bool drive=clearMagazineDrive(),authored=clearAuthoredHand();
    const bool ok=!handLease_&&drive&&authored;
    if(!ok&&traceActive_)spdlog::warn("Magazine hand cleanup pending: visual={} target={} contacts={} hand={}",handLease_,targetLease_,contactLease_,static_cast<unsigned>(magazineHand_));
    return ok;
}
bool ReloadDriver::clearMagazineDrive() noexcept {
    const auto owner=api_.slide.owner;
    if(targetLease_&&cleared(api_.grab->clearHeldObjectTarget(owner,magazineHand_)))targetLease_=false;
    if(contactLease_&&cleared(api_.contacts->clearHeldContacts(owner)))contactLease_=false;
    return !targetLease_&&!contactLease_;
}
bool ReloadDriver::clearAuthoredHand() noexcept {
    if(authoredHandLease_&&cleared(api_.authoredHands->clearAuthoredHand(api_.slide.owner,magazineHand_)))authoredHandLease_=false;
    return !authoredHandLease_;
}
bool ReloadDriver::leaseAuthoredHand(const core::Snapshot& frame,const Transform& magazineWorld) {
    if(!api_.authoredHands||!reserveMagazineHand(frame))return false;
    touch::AuthoredHand request;request.hand=magazineHand_;
    request.flags=static_cast<unsigned>(touch::AuthoredFlag::ReserveGrab)|static_cast<unsigned>(touch::AuthoredFlag::Attached);
    request.referenceFormId=binding_.weaponForm;request.contactWorldGame={magazineWorld.translate[0],magazineWorld.translate[1],magazineWorld.translate[2]};
    if(api_.authoredHands->getSample(api_.slide.owner,&request.sample)!=Status::Ok)return false;
    const auto status=api_.authoredHands->setAuthoredHand(api_.slide.owner,&request);
    if(status!=Status::Ok){spdlog::warn("Inserted magazine hand lease rejected: status={} hand={}",static_cast<unsigned>(status),static_cast<unsigned>(magazineHand_));return false;}
    authoredHandLease_=true;return true;
}
bool ReloadDriver::grabHeld(bool validHand) const noexcept {
    input::RawWandButtonState button;
    return validHand&&api_.input->getRawWandButtonState(api_.slide.owner,magazineHand_,2,&button)==Status::Ok&&button.available&&button.held;
}
bool ReloadDriver::waitForMagazine(Status status) {
    if(status!=magazineWait_)spdlog::info("Magazine guide paused: status={} ref={:08X}; physical grab and weapon state retained",static_cast<unsigned>(status),magazineReference_);
    magazineWait_=status;return clearHand();
}
Status ReloadDriver::updateMagazineCollision() {
    if(unitLoading())return Status::Ok;
    const bool absent=magazine_.phase()!=MagazinePhase::Seated;
    if(absent||parkedMagazineCount_){
        weaponparts::CollisionSuppression request;request.weaponGenerationKey=binding_.generation;
        if(absent){request.sourceCount=magazineSources_[0]==magazineSources_[1]?1u:2u;std::copy_n(magazineSources_.begin(),request.sourceCount,request.sourceKeys);}
        for(std::size_t i=0;i<parkedMagazineCount_;++i)request.sourceKeys[request.sourceCount++]=parkedMagazineSources_[i];
        const auto sample=api_.slide.parts->getSample(api_.slide.owner,&request.sample);if(sample!=Status::Ok)return sample;
        const auto status=api_.slide.parts->setCollisionSuppression(api_.slide.owner,kReloadWeaponSlot,&request);if(status!=Status::Ok)return status;
        if(!magazineCollisionLease_)spdlog::info("Reload: installed magazine collision disabled sources={},{}; loose magazine collision retained",magazineSources_[0],magazineSources_[1]);
        magazineCollisionLease_=true;
    }else if(magazineCollisionLease_){
        const auto status=api_.slide.parts->clearCollisionSuppression(api_.slide.owner,kReloadWeaponSlot);if(!cleared(status))return status;
        magazineCollisionLease_=false;spdlog::info("Reload: seated magazine collision restored");
    }
    return Status::Ok;
}
bool ReloadDriver::guardRecovery(const core::Snapshot& frame,
    std::uint32_t weapon,std::uint64_t generation,bool manualCycle) {
    paper::api::physical_reload::Request control;control.weaponFormId=weapon;control.weaponGenerationKey=generation;
    control.flags=manualCycle?static_cast<unsigned>(paper::api::physical_reload::Flag::ManualCycle):0u;
    control.observedFrame=frame.sample.frameIndex;control.worldGeneration=frame.sample.worldGeneration;control.skeletonGeneration=frame.sample.skeletonGeneration;
    control.rockProviderGeneration=frame.sample.providerGeneration;
    if(api_.slide.paper->acquire(api_.slide.paperOwner,&control)==paper::api::Status::Ok)paperLease_=true;
    const Hand firing=firingHand(*api_.slide.weapon,api_.slide.owner);
    if(firing!=Hand::Left&&firing!=Hand::Right)return false;
    input::ReloadGestureRequest input;input.weaponSlot=kReloadWeaponSlot;input.hand=firing;input.weaponFormId=weapon;input.weaponGenerationKey=generation;
    input.flags=reloadGestureFlags(true);
    if(api_.input->getSample(api_.slide.owner,&input.sample)!=Status::Ok||api_.input->setReloadGesture(api_.slide.owner,&input)!=Status::Ok)return false;
    inputLease_=true;return true;
}
bool ReloadDriver::configureMountedTargets(std::span<const weaponparts::Source> sources) {
    mountedTargetCount_=0;
    for(const auto& source:sources) {
        if(source.weaponGenerationKey!=binding_.generation||source.bodyId==0x7fffffff)continue;
        const auto* node=&source;bool matches=false;
        for(unsigned depth=0;node&&depth<64;++depth) {
            if(node->sourceKey==magazineSources_[0]){matches=true;break;}
            const auto parent=node->parentKey;node=nullptr;
            for(const auto& candidate:sources)if(candidate.sourceKey==parent&&candidate.weaponGenerationKey==binding_.generation){if(node)return false;node=&candidate;}
        }
        if(!matches)continue;
        if(mountedTargetCount_==mountedTargets_.size())return false;
        auto& target=mountedTargets_[mountedTargetCount_++];target={};
        target.flags=static_cast<unsigned>(weaponparts::TargetFlag::MatchSourceKey)|static_cast<unsigned>(weaponparts::TargetFlag::NonExclusive);
        target.grabMode=weaponparts::GrabMode::AttachOnly;target.weaponGenerationKey=binding_.generation;
        target.sourceKey=source.sourceKey;target.bodyId=source.bodyId;target.groupId=2;target.priority=100;
    }
    return mountedTargetCount_>0;
}
bool ReloadDriver::prepareMountedAcquisition(const core::Snapshot& frame) {
    if(!api_.magazineOwner||unitLoading())return true;
    Hand pressed=Hand::None;
    for(unsigned i=0;i<2;++i){
        const auto side=i==0?Hand::Left:Hand::Right;
        input::RawWandButtonState button;
        const bool available=api_.input->getRawWandButtonState(api_.slide.owner,side,2,&button)==Status::Ok&&button.available&&button.sampleAgeMilliseconds<=100;
        grab::HandInteractionState state;
        const bool free=api_.grab->getHandInteractionState(api_.slide.owner,side,&state)==Status::Ok&&
            state.worldGeneration==frame.sample.worldGeneration&&state.skeletonGeneration==frame.sample.skeletonGeneration&&state.providerGeneration==frame.sample.providerGeneration&&
            state.frameIndex<=frame.sample.frameIndex&&frame.sample.frameIndex-state.frameIndex<=1&&pouchHandFree(state);
        // ROCK may already have captured an ordinary body grip during this
        // frame. The preceding free sample admits that same fresh press, but
        // never converts a previously occupied hand or an already-held grab.
        if(available&&mountedInputSeen_[i]&&!mountedInputHeld_[i]&&button.held&&(free||mountedHandFree_[i])&&
           (side==Hand::Left||supportsRightMagazine()))pressed=side;
        mountedInputSeen_[i]=available;mountedInputHeld_[i]=available&&button.held;mountedHandFree_[i]=free;
    }
    if(insertedHold_||withdrawing_||retainedHandoff_||magazine_.phase()!=MagazinePhase::Seated)return true;
    if(mountedTargetsActive_){
        weaponparts::GripState grip;
        const bool attached=api_.slide.parts->getGripState(api_.magazineOwner,mountedAdmissionHand_,&grip)==Status::Ok&&
            grip.active&&grip.attachOnly&&grip.targetOwner==api_.magazineOwner&&grip.targetGroupId==2&&grip.weaponGenerationKey==binding_.generation;
        if(attached)return true;
        if(frame.sample.frameIndex<=mountedAdmissionFrame_+1)return true;
        if(!clearMountedTargets())return false;
        mountedAdmissionHand_=Hand::None;
    }
    if(pressed==Hand::None)return true;
    const auto status=api_.slide.parts->setPartTargets(api_.magazineOwner,kReloadWeaponSlot,mountedTargets_.data(),mountedTargetCount_);
    if(status!=Status::Ok)return false;
    mountedTargetsActive_=true;mountedAdmissionHand_=pressed;mountedAdmissionFrame_=frame.sample.frameIndex;
    return true;
}
bool ReloadDriver::clearMountedTargets() noexcept {
    if(mountedTargetsActive_){
        const auto status=api_.slide.parts->clearPartTargets(api_.magazineOwner,kReloadWeaponSlot);
        if(cleared(status))mountedTargetsActive_=false;
        else if(traceActive_)spdlog::warn("Installed magazine target release rejected: status={} owner={}",static_cast<unsigned>(status),api_.magazineOwner);
    }
    return !mountedTargetsActive_;
}
bool ReloadDriver::reserveMagazineHand(const core::Snapshot& frame) {
    // This legacy reservation always targets the configured off-hand. When
    // the primary hand reloads, reserving it would steal the weapon's support
    // hand; the physical-hand authored lease already owns magazine posing.
    const Hand primary=firingHand(*api_.slide.weapon,api_.slide.owner);
    if(primary==Hand::None)return false;
    if(magazineHand_==primary)return releaseMagazineReservation();
    grab::HandReservationRequest request;request.weaponSlot=kReloadWeaponSlot;request.hand=magazineHand_;request.reservation=grab::HandReservationKind::ReloadReserved;request.leaseFrames=2;
    request.worldGeneration=frame.sample.worldGeneration;request.skeletonGeneration=frame.sample.skeletonGeneration;request.providerGeneration=frame.sample.providerGeneration;
    const auto& api=*api_.grab;
    const auto status=reservationLease_?api.renewHandReservation(api_.slide.owner,&request):api.acquireHandReservation(api_.slide.owner,&request);
    if(status!=Status::Ok){spdlog::warn("Retained magazine reservation rejected: status={} hand={}",static_cast<unsigned>(status),static_cast<unsigned>(magazineHand_));return false;}
    reservationLease_=true;return true;
}
bool ReloadDriver::releaseMagazineReservation() noexcept {
    if(reservationLease_&&cleared(api_.grab->releaseHandReservation(api_.slide.owner)))reservationLease_=false;
    return !reservationLease_;
}
ReloadDriver::RetainedGrab ReloadDriver::adoptRetainedMagazine(const core::Snapshot& frame,
    const Transform& weaponWorld,const hands::HandFrame& hand,std::uint32_t reference) {
    // A held grab button can acquire the new reference before ForceGrab is
    // queued (or while it is pending). Actual ownership is success, not a
    // reason to wait for an empty hand and eventually disable the reload.
    const auto& grabApi=*api_.grab;
    grab::HandInteractionState held;
    if(grabApi.getHandInteractionState(api_.slide.owner,magazineHand_,&held)!=Status::Ok||
        held.hand!=magazineHand_||(held.flags&9)!=9||held.phase!=grab::HandInteractionPhase::Holding||
        held.targetFormId!=reference||!held.heldBodyCount||!held.gripSequence||
        held.worldGeneration!=frame.sample.worldGeneration||held.skeletonGeneration!=frame.sample.skeletonGeneration||held.providerGeneration!=frame.sample.providerGeneration||
        held.frameIndex>frame.sample.frameIndex||frame.sample.frameIndex-held.frameIndex>1)return RetainedGrab::Waiting;
    grab::HeldObjectPose body;
    if(api_.grab->getHeldObjectPose(api_.slide.owner,magazineHand_,&body)!=Status::Ok||body.hand!=magazineHand_||
        body.referenceFormId!=reference||body.gripSequence!=held.gripSequence||!validTransform(body.rootWorld)||
        body.sample.worldGeneration!=frame.sample.worldGeneration||body.sample.skeletonGeneration!=frame.sample.skeletonGeneration||body.sample.providerGeneration!=frame.sample.providerGeneration||
        body.sample.frameIndex>frame.sample.frameIndex||frame.sample.frameIndex-body.sample.frameIndex>1)return RetainedGrab::Waiting;
    if(magazineCommand_){
        const auto status=grabApi.cancelInteractionCommand(api_.slide.owner,magazineCommand_);
        if(status==Status::AlreadyCommitted)return RetainedGrab::Waiting;
        if(status!=Status::Ok&&status!=Status::RequestNotFound){spdlog::warn("Retained magazine redundant grab cancellation rejected: status={} command={}",static_cast<unsigned>(status),magazineCommand_);return RetainedGrab::Failed;}
        magazineCommand_=0;
    }
    if(!releaseMagazineReservation())return RetainedGrab::Failed;
    magazineReference_=reference;cooldownReference_=reference;captureCooldown_=1.f;
    magazine_.supply(*profile_,compose(inverse(weaponWorld),hand.transform),magazineHand_);
    magazine_.requireGuideExit();withdrawing_=mountedHeld_=retainedHandoff_=false;
    soundEvent(SoundTrigger::MagazineGrab);soundInsertion_=0;
    spdlog::info("Reload: withdrawn magazine ownership confirmed ref={:08X} body={} grip={}; insertion blocked for one second",reference,body.bodyId,body.gripSequence);
    traceMagazine("handoff-confirmed");
    return RetainedGrab::Adopted;
}
void ReloadDriver::traceMagazine(const char* event,bool force) {
    if((!traceActive_&&!force)||!profile_||!api_.magazineOwner)return;
    const auto owner=api_.slide.owner;
    weaponparts::GripState part;
    const auto partStatus=api_.slide.parts->getGripState(api_.magazineOwner,magazineHand_,&part);
    grab::HandInteractionState held;
    const auto heldStatus=api_.grab->getHandInteractionState(owner,magazineHand_,&held);
    input::RawWandButtonState button;
    const auto buttonStatus=api_.input->getRawWandButtonState(owner,magazineHand_,2,&button);
    const auto reference=native_.extractedReference();Transform loose;
    const bool looseReady=reference&&native_.magazinePose(reference,loose);
    spdlog::info("Magazine trace event={} frame={} generations={}/{}/{} weapon={:08X} magazine={:06X} hand={} phase={} mounted={} withdrawing={} handoff={} abandon={}/{} targets={} reservation={} poseLease={} distance={:.3f} clearance={:.3f} wait={:.3f} dropping={} ref={:08X} loose3D={} command={}",
        event,traceFrame_.sample.frameIndex,traceFrame_.sample.worldGeneration,traceFrame_.sample.skeletonGeneration,traceFrame_.sample.providerGeneration,binding_.weaponForm,profile_->record.localId,static_cast<unsigned>(magazineHand_),static_cast<unsigned>(magazine_.phase()),
        mountedHeld_,withdrawing_,retainedHandoff_,abandonHandoff_,abandonRelease_,mountedTargetsActive_,reservationLease_,handLease_,withdrawalDistance_,profile_->travel*.1f,handoffSeconds_,native_.dropping(),reference,looseReady,magazineCommand_);
    spdlog::info("Magazine trace ownership frame={} partStatus={} active={} attachOnly={} owner={} group={} grip={} weaponGeneration={} expectedOwner={} expectedGeneration={} heldStatus={} heldFrame={} heldGenerations={}/{}/{} phase={} flags={:08X} target={:08X} bodies={} heldGrip={} handoffAvailable={} buttonStatus={} available={} held={} reason={} ageMs={:.2f}",
        traceFrame_.sample.frameIndex,static_cast<unsigned>(partStatus),part.active,part.attachOnly,part.targetOwner,part.targetGroupId,part.gripSequence,part.weaponGenerationKey,api_.magazineOwner,binding_.generation,
        static_cast<unsigned>(heldStatus),held.frameIndex,held.worldGeneration,held.skeletonGeneration,held.providerGeneration,static_cast<unsigned>(held.phase),held.flags,held.targetFormId,held.heldBodyCount,held.gripSequence,
        heldStatus==Status::Ok&&handoffAvailable(held,traceFrame_,magazineHand_),static_cast<unsigned>(buttonStatus),button.available,button.held,static_cast<unsigned>(button.availabilityReason),static_cast<float>(button.sampleAgeMilliseconds));
    hands::HandFrame raw,presented;
    const auto rawStatus=api_.slide.hands->getHandFrame(owner,magazineHand_,&raw);
    const auto visualStatus=api_.slide.hands->getPresentedHandFrame?api_.slide.hands->getPresentedHandFrame(owner,magazineHand_,&presented):Status::NotReady;
    const auto& expected=poseWitnesses_[presented.sample.frameIndex%poseWitnesses_.size()];
    const bool comparable=visualStatus==Status::Ok&&expected.hand==magazineHand_&&presented.hand==magazineHand_&&handMatches(presented,expected.frame);
    Transform rawLocal{},requestedLocal{},presentedLocal{},looseLocal{};float positionError=-1,rotationError=-1;
    if(rawStatus==Status::Ok&&handMatches(raw,traceFrame_))rawLocal=compose(inverse(traceWeaponWorld_),raw.transform);
    if(looseReady)looseLocal=compose(inverse(traceWeaponWorld_),loose);
    if(comparable){
        requestedLocal=compose(inverse(expected.weaponWorld),expected.requested);
        presentedLocal=compose(inverse(expected.weaponWorld),presented.transform);
        positionError=rotationError=0;
        for(int i=0;i<3;++i){const auto d=presented.transform.translate[i]-expected.requested.translate[i];positionError+=d*d;}
        positionError=std::sqrt(positionError);
        for(int i=0;i<9;++i)rotationError=std::max(rotationError,std::abs(presented.transform.rotate[i]-expected.requested.rotate[i]));
    }
    spdlog::info("Magazine trace pose frame={} rawStatus={} rawFrame={} rawFlags={:08X} rawLocal=({:.3f},{:.3f},{:.3f}) visualStatus={} visualFrame={} visualFlags={:08X} requestFrame={} sameFrame={} positionError={:.3f} rotationError={:.4f} requestedLocal=({:.3f},{:.3f},{:.3f}) presentedLocal=({:.3f},{:.3f},{:.3f}) looseLocal=({:.3f},{:.3f},{:.3f})",
        traceFrame_.sample.frameIndex,static_cast<unsigned>(rawStatus),raw.sample.frameIndex,raw.flags,rawLocal.translate[0],rawLocal.translate[1],rawLocal.translate[2],
        static_cast<unsigned>(visualStatus),presented.sample.frameIndex,presented.flags,expected.frame.sample.frameIndex,comparable,positionError,rotationError,
        requestedLocal.translate[0],requestedLocal.translate[1],requestedLocal.translate[2],presentedLocal.translate[0],presentedLocal.translate[1],presentedLocal.translate[2],looseLocal.translate[0],looseLocal.translate[1],looseLocal.translate[2]);
    if(magazineCommand_){
        grab::InteractionCommandResult result;
        const auto status=api_.grab->getInteractionCommandResult(owner,magazineCommand_,&result);
        spdlog::info("Magazine trace command={} status={} kind={} state={} failure={} stage={} failureStage={} target={:08X} body={} resultFrame={} accepted={} committed={} applied={}",
            magazineCommand_,static_cast<unsigned>(status),static_cast<unsigned>(result.kind),static_cast<unsigned>(result.state),static_cast<unsigned>(result.failure),static_cast<unsigned>(result.stage),static_cast<unsigned>(result.failureStage),result.targetFormId,result.targetBodyId,result.frameIndex,result.acceptedFrame,result.committedFrame,result.appliedFrame);
    }
}
bool ReloadDriver::updateMountedMagazine(const core::Snapshot& frame,const Transform& weaponWorld,
    const hands::HandFrame& hand,bool validHand,const Transform* /*palm*/) {
    if(!api_.magazineOwner||unitLoading())return true;
    const auto local=validHand?compose(inverse(weaponWorld),hand.transform):Transform{};
    weaponparts::GripState grip;
    const bool attached=magazineHand_==mountedAdmissionHand_&&api_.slide.parts->getGripState(api_.magazineOwner,magazineHand_,&grip)==Status::Ok&&
        grip.active&&grip.attachOnly&&grip.gripSequence&&grip.weaponGenerationKey==binding_.generation&&
        grip.targetOwner==api_.magazineOwner&&grip.targetGroupId==2;
    // Control frames are separate from the authored visual wrist. Latching
    // the raw baseline before posing prevents the pose adjustment from pulling.
    const bool heldNow=validHand&&(attached||(insertedHold_&&grabHeld(validHand)));
    if(heldNow&&!withdrawing_&&!retainedHandoff_){
        if(!mountedOriginValid_){std::copy_n(local.translate,3,mountedOrigin_.begin());mountedOriginValid_=true;}
        mountedPullDistance_=0;
        for(int i=0;i<3;++i)mountedPullDistance_+=(local.translate[i]-mountedOrigin_[i])*profile_->outward[i];
    }else if(!heldNow){mountedOriginValid_=false;mountedPullDistance_=0;}
    if(attached&&!traceActive_){traceActive_=true;traceSamples_=0;traceElapsed_=0;traceMagazine("installed-grip-acquired");}
    if(traceActive_){
        traceElapsed_+=frame.deltaSeconds;
        if(traceSamples_<24&&traceElapsed_>=.25f){traceElapsed_=0;++traceSamples_;traceMagazine("sample");}
        if(!attached&&!mountedHeld_&&!withdrawing_&&!retainedHandoff_){traceMagazine("installed-grip-ended");traceActive_=false;}
    }
    if(captureCooldown_>0)captureCooldown_=std::max(0.f,captureCooldown_-frame.deltaSeconds);
    if(insertedHold_){
        if(grabHeld(validHand)){
            mountedHeld_=magazine_.phase()==MagazinePhase::Seated;
            const auto seat=compose(weaponWorld,profile_->seat);
            return clearMountedTargets()&&leaseAuthoredHand(frame,seat)&&handPose(frame,seat);
        }
        insertedHold_=mountedHeld_=false;
        const bool handCleared=clearHand(),reservationCleared=releaseMagazineReservation();
        if(!handCleared||!reservationCleared)return false;
        spdlog::info("Reload: inserted magazine grip released by hand");
    }
    if(retainedHandoff_||withdrawing_) {
        if(!grabHeld(validHand)) {
            if(!abandonHandoff_)traceMagazine("grab-input-ended");
            if(retainedHandoff_)abandonHandoff_=true;
            else {if(!native_.retainDrop(withdrawalDistance_,false))return false;withdrawing_=mountedHeld_=false;}
            if(!clearMountedTargets()||!clearHand()||!releaseMagazineReservation())return false;
            return true;
        }
        const auto reference=native_.extractedReference();
        if(reference){
            // The loose magazine must be available to ordinary/forced grabs
            // once it clears the weapon; the authored seated hold ends here.
            if(!clearAuthoredHand()||!clearMountedTargets()||!reserveMagazineHand(frame))return false;
            if(!attached){
                const auto adopted=adoptRetainedMagazine(frame,weaponWorld,hand,reference);
                if(adopted!=RetainedGrab::Waiting)return adopted==RetainedGrab::Adopted;
            }
        }
        if(withdrawing_) {
            withdrawalDistance_=0;
            for(int i=0;i<3;++i)withdrawalDistance_+=(local.translate[i]-withdrawalStart_[i])*profile_->outward[i];
            withdrawalDistance_=std::max(0.f,withdrawalDistance_);
            if(!native_.retainDrop(withdrawalDistance_,true)){spdlog::warn("Retained magazine distance rejected: frame={} distance={}",frame.sample.frameIndex,withdrawalDistance_);return false;}
            if(authoredHandLease_&&!leaseAuthoredHand(frame,compose(weaponWorld,magazineRailPose(*profile_,withdrawalDistance_))))return false;
            if(reference) {
                // The body exists outside the magwell. Clear the part owner,
                // block support reacquisition, then wait for its release before
                // submitting the ordinary exact-reference ForceGrab command.
                handoffSeconds_+=frame.deltaSeconds;
                if(handoffSeconds_>1.5f){spdlog::warn("Retained magazine handoff timed out ref={:08X} partHeld={}",reference,attached);return false;}
                Transform pose;grab::HandInteractionState state;
                if(!attached&&native_.magazinePose(reference,pose)&&api_.grab->getHandInteractionState(api_.slide.owner,magazineHand_,&state)==Status::Ok&&handoffAvailable(state,frame,magazineHand_)) {
                    grab::ForceGrabRequest request;request.hand=magazineHand_;request.targetFormId=reference;request.maxDistanceGame=128;
                    request.worldGeneration=frame.sample.worldGeneration;request.skeletonGeneration=frame.sample.skeletonGeneration;request.providerGeneration=frame.sample.providerGeneration;
                    const auto status=api_.grab->requestForceGrab(api_.slide.owner,&request,&magazineCommand_);
                    if(status!=Status::RequestQueued||!magazineCommand_){spdlog::warn("Retained magazine ForceGrab submission rejected: status={} command={} ref={:08X}",static_cast<unsigned>(status),magazineCommand_,reference);return false;}
                    magazineReference_=reference;withdrawing_=mountedHeld_=false;retainedHandoff_=true;
                    cooldownReference_=reference;captureCooldown_=1.f;
                    spdlog::info("Reload: withdrawn magazine handoff queued ref={:08X}; insertion blocked for one second",reference);
                    traceMagazine("handoff-queued");
                }
            }
        }
        return handPose(frame,compose(weaponWorld,magazineRailPose(*profile_,withdrawalDistance_)));
    }
    const bool wasHeld=mountedHeld_;
    mountedHeld_=magazine_.phase()==MagazinePhase::Seated&&attached&&validHand;
    if(wasHeld&&!mountedHeld_&&!clearHand())return false;
    if(magazine_.phase()!=MagazinePhase::Seated)return clearMountedTargets();
    if(!validHand)return mountedHeld_?handPose(frame,compose(weaponWorld,profile_->seat)):clearMountedTargets();
    // Source-body contact selects the magazine. Targets are armed only by a
    // fresh free-hand grab; the saved palm controls presentation, not admission.
    return !mountedHeld_||handPose(frame,compose(weaponWorld,profile_->seat));
}
bool ReloadDriver::firingBlocked(const SlideDriver& slide) const noexcept {
    if(chamberlessFeed_)return !feedPresent()||!lastCount_||slide.held()||slide.progress()>.001f;
    if(openBolt_)return chambered_||magazine_.phase()!=MagazinePhase::Seated||!lastCount_||!slide.locked()||slide.held()||slide.progress()>.001f;
    return !chambered_||slide.active();
}
bool ReloadDriver::captureForSave(const SlideDriver& slide) noexcept {
    if(!profile_)return true;
    std::uint32_t count{};if(!native_.countForSave(count))return false;
    // Native reload activity during a provider interruption cannot manufacture
    // a magazine/refill. Our completed physical transfers already set lastCount_.
    count=std::min(count,lastCount_);
    const bool present=feedPresent(),manual=slide.mechanism()==Mechanism::ManualBolt;
    bool chamber=chambered_,spent=spentCase_;
    auto savedChambers=chambers_;
    if(savedChambers.count()&&!savedChambers.consumeTo(count))return false;
    if(count<lastCount_){if(manual){chamber=false;spent=true;}else chamber=!chamberlessFeed_&&!openBolt_&&present&&count>0;}
    const bool caught=slide.locked()||(!openBolt_&&!manual&&slide.catchesLastShot()&&count<lastCount_&&!count&&!emptyLatched_);
    const auto rounds=present?count-(chamber&&count?1u:0u):0u;
    const auto flags=(chamber?Chamber:0u)|(present?Installed:0u)|(spent?SpentCase:0u)|
        (manualLock_?ManualCatch:0u)|(inserted_?NeedsCycle:0u)|(caught?CatchOpen:0u)|(savedChambers.count()?savedChambers.storedFlags():0u);
    // Persist any shot after the last animation sample without advancing the
    // live driver: the resumed frame still processes its normal shot/catch.
    const auto saved=native_.saveAmmunition(rounds,flags,slide.savedMechanism());
    if(saved&&slide.presentationProfile())native_.capturePresentation(*slide.presentationProfile(),slide.presentationTrackKeys(),slide.presentationDrives());
    return saved;
}
bool ReloadDriver::clear() noexcept {
    traceMagazine("binding-cleared");traceActive_=false;traceSamples_=0;traceElapsed_=0;poseWitnesses_={};
    sounds_=nullptr;soundGate_.reset();soundForms_.fill(0);soundFailures_=0;dryArmed_=false;soundInsertion_=0;
    profile_=nullptr;chambers_={};chamberProfiles_.clear();loadingChamber_=0;openBolt_=chamberlessFeed_=openingFeedAccess_=loadingAccessOpen_=false;restoreMechanism_={};native_.clear();magazine_.reset();
    bool ok=clearHand();ok=clearLoadingParts()&&ok;loadingProgress_=-1;const bool targetsCleared=clearMountedTargets(),reservationCleared=releaseMagazineReservation();ok=targetsCleared&&reservationCleared&&ok;
    if(magazineCollisionLease_) {
        if(cleared(api_.slide.parts->clearCollisionSuppression(api_.slide.owner,kReloadWeaponSlot)))magazineCollisionLease_=false;
        else ok=false;
    }
    if(magazineCommand_) {
        const auto status=api_.grab->cancelInteractionCommand(api_.slide.owner,magazineCommand_);
        if(cleared(status)||status==Status::RequestNotFound)magazineCommand_=0;
        else ok=false;
    }
    if(!magazineCommand_){magazineReference_=0;releasingMagazine_=false;}
    insertedHold_=mountedHeld_=withdrawing_=retainedHandoff_=abandonHandoff_=abandonRelease_=false;
    magazineWait_=Status::Ok;paperWaiting_=false;mountedOriginValid_=false;mountedPullDistance_=0;
    mountedInputSeen_={};mountedInputHeld_={};mountedHandFree_={};mountedAdmissionHand_=Hand::None;mountedAdmissionFrame_=0;
    mountedTargetCount_=cooldownReference_=0;captureCooldown_=withdrawalDistance_=handoffSeconds_=0;
    if(inputLease_&&cleared(api_.input->clearReloadGesture(api_.slide.owner)))inputLease_=false;
    if(paperLease_) {
        const auto status=api_.slide.paper->clear(api_.slide.paperOwner);
        if(status==paper::api::Status::Ok||status==paper::api::Status::UnknownOwner)paperLease_=false;
    }
    lastTapSequence_=0;inputHand_=Hand::None;inputSeen_=emptyLatched_=chambered_=feedOnClose_=inserted_=manualLock_=spentCase_=cycleArmed_=restoreCatch_=false;
    return ok&&!inputLease_&&!paperLease_;
}
bool ReloadDriver::handPose(const core::Snapshot& frame,const Transform& magazineWorld) {
    // ROCK owns the real held object and grip-button release. Do not reserve
    // the hand or suppress grab edges: that would make a supplied mag undroppable.
    animation::HandVisualAuthorityRequest pose;pose.hand=magazineHand_;pose.flags=3;
    // This callback runs after ROCK's weapon collision solve. The installed
    // magazine pose already uses that resolved weapon frame, so it must beat
    // both ROCK's fixed part grip (100) and its collision reframe (110).
    // Keep the authored priority after withdrawal becomes a loose grab.
    pose.priority=kAuthoredGripPriority;
    pose.fingerLocalTransformMask=32767;pose.worldTransform=compose(magazineWorld,magazineHand(*profile_,magazineHand_));
    const auto& fingers=magazineHand_==Hand::Right?profile_->rightGrip.fingers:profile_->fingers;
    std::copy(fingers.begin(),fingers.end(),pose.fingerLocalTransforms);
    pose.leaseFrames=2;pose.worldGeneration=frame.sample.worldGeneration;pose.skeletonGeneration=frame.sample.skeletonGeneration;pose.providerGeneration=frame.sample.providerGeneration;
    const auto status=api_.animation->setHandVisualAuthority(api_.slide.owner,&pose);
    if(status!=Status::Ok){spdlog::warn("Magazine hand pose rejected: status={} frame={} hand={} position=({:.3f},{:.3f},{:.3f})",static_cast<unsigned>(status),frame.sample.frameIndex,static_cast<unsigned>(magazineHand_),pose.worldTransform.translate[0],pose.worldTransform.translate[1],pose.worldTransform.translate[2]);return false;}
    if(traceActive_)poseWitnesses_[frame.sample.frameIndex%poseWitnesses_.size()]={frame,magazineHand_,pose.worldTransform,traceWeaponWorld_};
    handLease_=true;return true;
}
bool ReloadDriver::updateMagazine(const core::Snapshot& frame,const Transform& weaponWorld,const hands::HandFrame& hand,bool handValid,bool pouchGrab) {
    const auto& grabApi=*api_.grab;const auto owner=api_.slide.owner;
    grab::HandInteractionState held;
    const auto heldStatus=grabApi.getHandInteractionState(owner,magazineHand_,&held);
    if(heldStatus!=Status::Ok||!(held.flags&1)||
        held.worldGeneration!=frame.sample.worldGeneration||held.skeletonGeneration!=frame.sample.skeletonGeneration||held.providerGeneration!=frame.sample.providerGeneration||
        held.frameIndex>frame.sample.frameIndex||frame.sample.frameIndex-held.frameIndex>1){spdlog::warn("Magazine held publication rejected: status={} frame={} published={} flags={:08X} generations={}/{}/{} expected={}/{}/{}",static_cast<unsigned>(heldStatus),frame.sample.frameIndex,held.frameIndex,held.flags,held.worldGeneration,held.skeletonGeneration,held.providerGeneration,frame.sample.worldGeneration,frame.sample.skeletonGeneration,frame.sample.providerGeneration);return false;}
    if(magazineWait_!=Status::Ok&&(!held.heldBodyCount||held.targetFormId!=magazineReference_)){
        magazineWait_=Status::Ok;magazineReference_=0;magazine_.dropped();return clearHand();
    }
    if(magazineCommand_) {
        grab::InteractionCommandResult result;
        const auto resultStatus=grabApi.getInteractionCommandResult(owner,magazineCommand_,&result);
        if(resultStatus!=Status::Ok){spdlog::warn("Magazine command read rejected: status={} command={}",static_cast<unsigned>(resultStatus),magazineCommand_);return false;}
        if(result.state==grab::InteractionCommandState::Queued){
            if(retainedHandoff_&&abandonHandoff_&&!abandonRelease_)grabApi.cancelInteractionCommand(owner,magazineCommand_);
            return true;
        }
        if(retainedHandoff_&&abandonHandoff_&&(result.state==grab::InteractionCommandState::Cancelled||
           result.state==grab::InteractionCommandState::Rejected||abandonRelease_)) {
            if(abandonRelease_&&result.state!=grab::InteractionCommandState::Succeeded)return false;
            magazineCommand_=0;magazineReference_=0;retainedHandoff_=abandonHandoff_=abandonRelease_=false;
            return clearHand()&&releaseMagazineReservation();
        }
        if(result.state!=grab::InteractionCommandState::Succeeded||result.targetFormId!=magazineReference_) {
            spdlog::warn("Magazine handoff rejected: command={} state={} failure={} ref={:08X}",magazineCommand_,static_cast<unsigned>(result.state),static_cast<unsigned>(result.failure),magazineReference_);
            traceMagazine("command-rejected");magazineCommand_=0;return false;
        }
        // Retained removal accepts both natural and commanded grabs through
        // the same exact-reference + solved-body witness above.
        if(retainedHandoff_&&!abandonHandoff_)return true;
        if(held.frameIndex<result.frameIndex)return true;
        magazineCommand_=0;
        if(retainedHandoff_&&abandonHandoff_) {
            if((held.flags&(1u<<3))&&held.targetFormId==magazineReference_) {
                grab::ForceReleaseRequest release;release.hand=magazineHand_;release.targetFormId=magazineReference_;release.flags=3;
                release.worldGeneration=frame.sample.worldGeneration;release.skeletonGeneration=frame.sample.skeletonGeneration;release.providerGeneration=frame.sample.providerGeneration;
                if(grabApi.requestForceRelease(owner,&release,&magazineCommand_)!=Status::RequestQueued||!magazineCommand_)return false;
                abandonRelease_=true;return true;
            }
            retainedHandoff_=abandonHandoff_=false;magazineReference_=0;return clearHand()&&releaseMagazineReservation();
        }
        if(releasingMagazine_) {
            // Selecting a just-released magazine also sets LooseObject. Only
            // actual held bodies contradict the completed release command.
            if(held.heldBodyCount&&(held.flags&(1u<<3))&&held.targetFormId==magazineReference_)return false;
            std::uint32_t remaining{};if(!native_.magazineRounds(magazineReference_,remaining))return false;
            if(!loadingAccessOpen_||(unitLoading()&&(remaining!=1||!feedHasRoom()))||(chambers_.count()&&chambers_.at(loadingChamber_)!=ChamberFeed::Content::Empty)){
                magazineReference_=0;releasingMagazine_=false;magazine_.dropped();return clearHand();
            }
            auto loadedChambers=chambers_;
            if(loadedChambers.count()&&!loadedChambers.insert(loadingChamber_))return false;
            const auto loaded=unitLoading()?lastCount_+remaining:remaining+(chambered_?1u:0u);
            if(!native_.fill(binding_.weaponForm,loaded))return false;
            if(!native_.consumeMagazine(magazineReference_)) {
                if(!native_.fill(binding_.weaponForm,lastCount_))spdlog::error("Magazine transfer failed and native count could not be restored");
                return false;
            }
            chambers_=loadedChambers;
            magazineReference_=0;releasingMagazine_=false;magazine_.seat();if(unitLoading())magazine_.eject();inserted_=!chamberlessFeed_&&!chambered_;emptyLatched_=false;lastCount_=loaded;
            soundEvent(SoundTrigger::MagazineSeated);soundInsertion_=0;
            if(insertedHold_){
                // Only the loose body's drive/contact leases end. The same
                // hand keeps its authored grip on the now-installed magazine.
                mountedHeld_=true;
                if(!clearMagazineDrive()||!handPose(frame,compose(weaponWorld,profile_->seat)))return false;
                spdlog::info("Reload: inserted magazine grip retained until grab release");
            }else if(!clearHand())return false;
            spdlog::info("Reload: physical magazine seated; magazine={} chamber={} total={}; {}",remaining,chambered_,loaded,chambered_?"ready to fire":"rack or release slide");
            return true;
        }
        if(!handValid||held.targetFormId!=magazineReference_||!(held.flags&(1u<<3))){spdlog::warn("Magazine grab completion has no matching hold: resultFrame={} heldFrame={} handValid={} expectedRef={:08X} actualRef={:08X} flags={:08X}",result.frameIndex,held.frameIndex,handValid,magazineReference_,held.targetFormId,held.flags);return false;}
        magazine_.supply(*profile_,compose(inverse(weaponWorld),hand.transform),magazineHand_);
        soundEvent(SoundTrigger::MagazineGrab);soundInsertion_=0;
        spdlog::info("Reload: physical magazine held ref={:08X} body={} grip={}",magazineReference_,held.primaryBodyId,held.gripSequence);
        if(!magazine_.carried())magazineReference_=0; // Spare drawn before ejection: normal world grip owns it.
    }
    if(magazine_.carried()&&(!(held.flags&(1u<<3))||held.targetFormId!=magazineReference_)) {
        spdlog::info("Reload: magazine released to world ref={:08X}",magazineReference_);
        magazineReference_=0;magazine_.dropped();return clearHand();
    }
    if(!withdrawing_&&(magazine_.phase()==MagazinePhase::Waiting||magazine_.phase()==MagazinePhase::Seated)&&handValid) {
        if(pouchGrab&&!pouchHandFree(held))spdlog::info("Ammo pouch draw ignored: supply hand unavailable flags={:08X} ref={:08X}",held.flags,held.targetFormId);
        Transform recovered;
        if(magazine_.phase()==MagazinePhase::Waiting&&(held.flags&(1u<<3))&&native_.magazinePose(held.targetFormId,recovered)) {
            // Published interaction state may still describe a released grab.
            // Confirm live ownership before adopting it or logging recovery.
            grab::HeldObjectPose live;
            const auto status=api_.grab->getHeldObjectPose(owner,magazineHand_,&live);
            if(status==Status::HandUnavailable)return clearHand();
            if(retryMagazine(status)){magazineReference_=held.targetFormId;return waitForMagazine(status);}
            if(status!=Status::Ok||live.referenceFormId!=held.targetFormId||live.gripSequence!=held.gripSequence)return false;
            magazineReference_=held.targetFormId;magazine_.supply(*profile_,compose(inverse(weaponWorld),hand.transform),magazineHand_);
            if(magazineWait_==Status::Ok){soundEvent(SoundTrigger::MagazineGrab);soundInsertion_=0;spdlog::info("Reload: recovered compatible magazine ref={:08X}",magazineReference_);}
        }else if(pouchGrab&&pouchHandFree(held)&&native_.hasReserve()) {
            const auto desired=compose(hand.transform,inverse(magazineHand(*profile_,magazineHand_)));
            magazineReference_=native_.spawnMagazine(desired);if(!magazineReference_)return false;
            grab::ForceGrabRequest request;request.hand=magazineHand_;request.targetFormId=magazineReference_;request.maxDistanceGame=128;
            request.worldGeneration=frame.sample.worldGeneration;request.skeletonGeneration=frame.sample.skeletonGeneration;request.providerGeneration=frame.sample.providerGeneration;
            if(grabApi.requestForceGrab(owner,&request,&magazineCommand_)!=Status::RequestQueued||!magazineCommand_)return false;
            spdlog::info("Ammo pouch: matching magazine drawn ref={:08X}; grab command={}",magazineReference_,magazineCommand_);
            return true;
        }
    }
    if(!magazine_.carried()){soundInsertion_=0;return true;}
    Transform actualWorld;
    if(!handValid||!native_.magazinePose(magazineReference_,actualWorld))return waitForMagazine(Status::NotReady);
    grab::HeldObjectPose physical;
    const auto physicalStatus=api_.grab->getHeldObjectPose(owner,magazineHand_,&physical);
    if(physicalStatus==Status::HandUnavailable){magazineWait_=Status::Ok;magazineReference_=0;magazine_.dropped();return clearHand();}
    if(retryMagazine(physicalStatus))return waitForMagazine(physicalStatus);
    if(physicalStatus!=Status::Ok||physical.referenceFormId!=magazineReference_||physical.gripSequence!=held.gripSequence||!validTransform(physical.rootWorld))return false;
    const auto actualLocal=compose(inverse(weaponWorld),physical.rootWorld),raw=compose(inverse(weaponWorld),hand.transform);
    bool loadingContact=false;
    if(magazine_.phase()==MagazinePhase::Free&&api_.slide.parts->queryContact){
        const auto actualPoint=transformPoint(actualLocal,profile_->capturePointInMagazine),seatPoint=transformPoint(profile_->seat,profile_->capturePointInMagazine);
        Point offset{};float depth=0;for(int i=0;i<3;++i){offset[i]=actualPoint[i]-seatPoint[i];depth+=offset[i]*profile_->outward[i];}
        depth=std::clamp(depth,0.f,profile_->travel);float radialSquared=0;
        for(int i=0;i<3;++i){const float d=offset[i]-profile_->outward[i]*depth;radialSquared+=d*d;}
        const auto radius=profile_->loadingAssistRadius();
        if(radialSquared<=radius*radius){
            std::uint32_t base{};Transform rendered{};Point center{};float bodyRadius{};
            if(NativeReload::worldMagazine(magazineReference_,base,rendered,center,bodyRadius)){
                const auto localCenter=transformPoint(inverse(rendered),center);
                const auto physicalCenter=transformPoint(physical.rootWorld,localCenter);
                weaponparts::ContactQuery query;query.pointGame={physicalCenter[0],physicalCenter[1],physicalCenter[2]};
                query.radiusGame=bodyRadius;weaponparts::ContactResult result;
                loadingContact=api_.slide.parts->queryContact(api_.slide.owner,kReloadWeaponSlot,&query,&result)==Status::Ok&&result.valid&&result.weaponGenerationKey==binding_.generation;
            }
        }
    }
    // Closing a loading port releases its guide, not the held object. A
    // pending handoff also checks access before consuming the loose round.
    if(!loadingAccessOpen_&&magazine_.phase()!=MagazinePhase::Free){magazine_.dropped();magazine_.supply(*profile_,raw,magazineHand_);}
    if(chambers_.count()&&magazine_.phase()==MagazinePhase::Free) {
        unsigned chosen=loadingChamber_;float best=std::numeric_limits<float>::max();
        const auto physicalPoint=transformPoint(actualLocal,profile_->capturePointInMagazine);
        for(unsigned i=0;i<chambers_.count();++i) {
            const auto seat=transformPoint(chamberProfiles_[i].seat,profile_->capturePointInMagazine);
            const auto& rail=chamberProfiles_[i];
            float projection=0;for(unsigned c=0;c<3;++c)projection+=(physicalPoint[c]-seat[c])*rail.outward[c];
            projection=std::clamp(projection,0.f,rail.travel);
            float distance=0;for(unsigned c=0;c<3;++c){const float delta=physicalPoint[c]-seat[c]-rail.outward[c]*projection;distance+=delta*delta;}
            if(distance<best){best=distance;chosen=i;}
        }
        if(chosen!=loadingChamber_){loadingChamber_=chosen;profile_=&chamberProfiles_[chosen];magazine_.dropped();magazine_.supply(*profile_,raw,magazineHand_);}
    }
    const auto before=magazine_.phase();magazine_.move(*profile_,raw,&actualLocal,feedHasRoom()&&(!chambers_.count()||chambers_.at(loadingChamber_)==ChamberFeed::Content::Empty)&&loadingAccessOpen_&&!native_.dropping()&&!(magazineReference_==cooldownReference_&&captureCooldown_>0),loadingContact);
    const bool inserting=magazine_.phase()==MagazinePhase::Rail||magazine_.phase()==MagazinePhase::Seating;
    if(inserting) {
        // Suppress the exact held body set, without releasing or replacing its
        // grab constraint. ROCK applies this after our callback, before physics.
        storage::Target contact;contact.hand=magazineHand_;contact.gripSequence=held.gripSequence;
        contact.reference.referenceFormId=magazineReference_;
        contact.reference.worldGeneration=frame.sample.worldGeneration;
        contact.reference.skeletonGeneration=frame.sample.skeletonGeneration;
        contact.reference.providerGeneration=frame.sample.providerGeneration;
        const auto status=api_.contacts->suppressHeldContacts(owner,&contact);
        if(status!=Status::Ok){spdlog::warn("Magazine contact suppression rejected status={} ref={:08X} grip={}",static_cast<unsigned>(status),magazineReference_,held.gripSequence);return false;}
        contactLease_=true;
    }else if(contactLease_) {
        if(!cleared(api_.contacts->clearHeldContacts(owner)))return false;
        contactLease_=false;
    }
    grab::HeldObjectTarget target;target.hand=magazineHand_;target.referenceFormId=magazineReference_;target.gripSequence=held.gripSequence;
    if(grabApi.getSample(owner,&target.sample)!=Status::Ok)return false;
    target.rootWorld=compose(weaponWorld,magazine_.pose());
    // The contact lease covers every collision during insertion. Do not also
    // request weapon pairs: that separate filter can reject and release a grab.
    const auto status=api_.grab->setHeldObjectTarget(owner,&target);
    if(status==Status::HandUnavailable) {
        // The provider publication can precede this frame's physical release.
        // Never turn an ordinary grip release into a stopped reload session.
        magazineWait_=Status::Ok;magazineReference_=0;magazine_.dropped();return clearHand();
    }
    if(retryMagazine(status))return waitForMagazine(status);
    if(status!=Status::Ok){spdlog::warn("Magazine drive rejected status={} ref={:08X}",static_cast<unsigned>(status),magazineReference_);return false;}
    if(magazineWait_!=Status::Ok){spdlog::info("Magazine guide resumed ref={:08X}",magazineReference_);magazineWait_=Status::Ok;}
    if(before!=magazine_.phase())spdlog::info("Reload: magazine phase {} -> {} ref={:08X} contacts={}",static_cast<unsigned>(before),static_cast<unsigned>(magazine_.phase()),magazineReference_,inserting?"suppressed":"normal");
    if(inserting){
        float distance=0;for(int i=0;i<3;++i)distance+=(actualLocal.translate[i]-profile_->seat.translate[i])*profile_->outward[i];
        const float progress=1-std::clamp(distance/profile_->travel,0.f,1.f);
        if(unitLoading())loadingProgress_=1-progress;
        soundCross(SoundTrigger::Insertion,soundInsertion_,progress);soundInsertion_=progress;
    }else {soundCross(SoundTrigger::Insertion,soundInsertion_,0);soundInsertion_=0;}
    targetLease_=true;
    if(!handPose(frame,actualWorld))return false;
    if(magazine_.phase()==MagazinePhase::Seating) {
        float error=0,rotationError=0;
        for(int i=0;i<3;++i){const auto d=actualLocal.translate[i]-profile_->seat.translate[i];error+=d*d;}
        for(int i=0;i<9;++i)rotationError=std::max(rotationError,std::abs(actualLocal.rotate[i]-profile_->seat.rotate[i]));
        // A target is not proof that the physical magazine reached the seat.
        // Use solved BODY readback; render prediction may briefly reach the
        // target even while contact holds the physical body outside the seat.
        const auto tolerance=profile_->captureRadius*.25f;
        if(error<=tolerance*tolerance&&rotationError<.05f) {
            // Reserve the hand before releasing the loose body, preventing
            // a world/weapon grab from stealing this continuous squeeze.
            insertedHold_=!unitLoading()&&grabHeld(handValid);
            if(insertedHold_&&(!leaseAuthoredHand(frame,compose(weaponWorld,profile_->seat))||!handPose(frame,compose(weaponWorld,profile_->seat))))return false;
            grab::ForceReleaseRequest release;release.hand=magazineHand_;release.targetFormId=magazineReference_;
            release.flags=static_cast<std::uint32_t>(grab::ForceReleaseFlag::RequireMatchingTarget)|static_cast<std::uint32_t>(grab::ForceReleaseFlag::ImmediateCollisionRestore);
            release.worldGeneration=frame.sample.worldGeneration;release.skeletonGeneration=frame.sample.skeletonGeneration;release.providerGeneration=frame.sample.providerGeneration;
            if(grabApi.requestForceRelease(owner,&release,&magazineCommand_)!=Status::RequestQueued||!magazineCommand_)return false;
            releasingMagazine_=true;
        }
    }
    return true;
}
SlideUpdate ReloadDriver::fail(const char* reason,SlideDriver& slide,std::uint32_t status) noexcept {
    if(traceActive_){traceMagazine(reason);traceActive_=false;}
    if(profile_) {
        const auto value=ammo();
        const auto flags=(value.chambered?Chamber:0u)|(value.magazinePresent?Installed:0u)|(spentCase_?SpentCase:0u)|
            (manualLock_?ManualCatch:0u)|(inserted_?NeedsCycle:0u)|(slide.locked()?CatchOpen:0u)|(chambers_.count()?chambers_.storedFlags():0u);
        if(!native_.saveAmmunition(value.magazine,flags,slide.savedMechanism()))spdlog::error("Could not preserve magazine state while stopping reload");
    }
    slide.clear();clear();slide.externalControl(false);
    return {SlideEvent::Failed,reason,status};
}
// Physical occupancy chooses the magazine hand; primary is only a tie-break
// when both hands are available. Keep queued transfers and carried magazines
// on their acquired hand until the existing release path finishes.
bool ReloadDriver::selectMagazineHand(const core::Snapshot& frame) {
    if(!profile_||ownsMagazineHand()||magazineCommand_)return true;
    const Hand primary=firingHand(*api_.slide.weapon,api_.slide.owner);
    if(primary!=Hand::Left&&primary!=Hand::Right)return false;
    const Hand preferred=primary==Hand::Right?Hand::Left:Hand::Right;
    const std::array<Hand,2> sides{preferred,primary};
    Hand free=Hand::None,held=Hand::None;
    for(const auto side:sides) {
        if(side==Hand::Right&&!supportsRightMagazine())continue;
        weaponparts::GripState part;
        if(api_.magazineOwner&&side==mountedAdmissionHand_&&api_.slide.parts->getGripState(api_.magazineOwner,side,&part)==Status::Ok&&
           part.active&&part.attachOnly&&part.gripSequence&&part.weaponGenerationKey==binding_.generation&&
           part.targetOwner==api_.magazineOwner&&part.targetGroupId==2){held=side;break;}
        grab::HandInteractionState state;
        if(api_.grab->getHandInteractionState(api_.slide.owner,side,&state)!=Status::Ok||
           state.hand!=side||!(state.flags&1)||state.worldGeneration!=frame.sample.worldGeneration||
           state.skeletonGeneration!=frame.sample.skeletonGeneration||state.providerGeneration!=frame.sample.providerGeneration||
           state.frameIndex>frame.sample.frameIndex||frame.sample.frameIndex-state.frameIndex>1)continue;
        Transform world;
        if(held==Hand::None&&(state.flags&static_cast<unsigned>(grab::HandInteractionFlag::LooseObject))&&
           state.heldBodyCount&&native_.magazinePose(state.targetFormId,world))held=side;
        if(free==Hand::None&&pouchHandFree(state))free=side;
    }
    const auto selected=held!=Hand::None?held:free;
    if(selected==Hand::None||selected==magazineHand_)return true;
    if(!clearHand())return false;
    magazineHand_=selected;
    mountedOriginValid_=false;mountedPullDistance_=0;
    spdlog::info("Reload magazine hand selected: physical={} primary={}",static_cast<unsigned>(selected),static_cast<unsigned>(primary));
    return true;
}
SlideUpdate ReloadDriver::update(const core::Snapshot& frame,SlideDriver& slide,bool pouchGrab,const Transform* leftPalm,const Transform* rightPalm,const Transform* rawLeftPalm,const Transform* rawRightPalm) {
    native_.ejectionFrame(frame);
    traceFrame_=frame;
    if(!profile_)return slide.update(frame,rawLeftPalm,rawRightPalm);
    if(restoreMechanism_.flags&MechanismState::Stored){
        if(slide.restoreMechanism(restoreMechanism_))emptyLatched_=slide.locked();
        restoreMechanism_={};
    }
    if(restoreCatch_){if(manualLock_&&slide.usesSlap())slide.latchNotch();else slide.lockOpen();restoreCatch_=false;emptyLatched_=true;}
    // Restore the sampled spent/uncocked presentation after save or rebind.
    if(spentCase_&&slide.mechanism()==Mechanism::ManualBolt)slide.shot();
    const float soundSlideBefore=slide.progress();const bool manualBefore=slide.held()||slide.active();const bool wasChambered=chambered_;
    const Hand firing=firingHand(*api_.slide.weapon,api_.slide.owner);
    if(firing!=Hand::Right&&firing!=Hand::Left)
        return fail("physical firing hand unavailable",slide);
    if(!prepareMountedAcquisition(frame))return fail("magazine contact acquisition unavailable",slide);
    if(!selectMagazineHand(frame))return fail("magazine hand transfer failed",slide);
    paper::api::physical_reload::Request request;request.weaponFormId=binding_.weaponForm;request.weaponGenerationKey=binding_.generation;
    if(slide.mechanism()==Mechanism::ManualBolt)request.flags=static_cast<std::uint32_t>(paper::api::physical_reload::Flag::ManualCycle);
    request.observedFrame=frame.sample.frameIndex;request.worldGeneration=frame.sample.worldGeneration;request.skeletonGeneration=frame.sample.skeletonGeneration;
    request.rockProviderGeneration=frame.sample.providerGeneration;
    const auto paperResult=api_.slide.paper->acquire(api_.slide.paperOwner,&request);
    if(paperResult!=paper::api::Status::Ok) {
        if(paperResult==paper::api::Status::NotReady||paperResult==paper::api::Status::StaleSnapshot){
            if(!paperWaiting_)spdlog::info("Reload waiting for PAPER: status={} weapon={:08X}; state retained",static_cast<unsigned>(paperResult),binding_.weaponForm);
            paperWaiting_=true;
            if(!slide.suspend()||!clearHand()||!guardRecovery(frame,binding_.weaponForm,binding_.generation,slide.mechanism()==Mechanism::ManualBolt))return fail("reload recovery control unavailable",slide);
            const auto collision=updateMagazineCollision();
            if(collision!=Status::Ok)return fail("magazine collision lease unavailable during recovery",slide,static_cast<unsigned>(collision));
            return {};
        }
        paper::api::physical_reload::State lease;
        const auto read=api_.slide.paper->read(api_.slide.paperOwner,&lease);
        spdlog::warn("Reload PAPER rejected: result={} stateFlags={:08X} frame={} observed={} leaseRead={} active={} owner={} expires={}",
            static_cast<unsigned>(paperResult),0u,frame.sample.frameIndex,frame.sample.frameIndex,static_cast<unsigned>(read),lease.active,lease.owner,lease.expiresAfterFrame);
        return fail("PAPER declined physical reload session",slide,static_cast<std::uint32_t>(paperResult));
    }
    if(paperWaiting_){
        std::uint32_t loaded{};
        if(!native_.count(binding_.weaponForm,loaded)||(loaded>lastCount_&&!native_.fill(binding_.weaponForm,lastCount_)))return fail("native ammunition reconciliation after PAPER pause failed",slide);
        spdlog::info("Reload resumed after PAPER readiness returned weapon={:08X}",binding_.weaponForm);paperWaiting_=false;
    }
    paperLease_=true;
    input::ReloadGestureRequest capture;capture.weaponSlot=kReloadWeaponSlot;capture.weaponFormId=binding_.weaponForm;capture.weaponGenerationKey=binding_.generation;
    capture.hand=firing;capture.flags=reloadGestureFlags(firingBlocked(slide));
    if(api_.input->getSample(api_.slide.owner,&capture.sample)!=Status::Ok||api_.input->setReloadGesture(api_.slide.owner,&capture)!=Status::Ok)
        return fail("firing-hand reload gesture lease unavailable",slide);
    inputLease_=true;input::ReloadGestureState button;
    if(api_.input->getReloadGesture(api_.slide.owner,&button)!=Status::Ok||!button.active||button.owner!=api_.slide.owner||button.hand!=capture.hand)
        return fail("firing-hand reload gesture lease lost",slide);
    // Only ROCK's completed short release requests reload. Holding A/X remains
    // the provider's scope gesture, including while the chamber is empty.
    const bool pressed=inputSeen_&&inputHand_==firing&&button.tapSequence!=lastTapSequence_;
    lastTapSequence_=button.tapSequence;inputHand_=firing;
    if(!inputSeen_)spdlog::info("Reload tap ownership active: frame={} hand={}; holds remain ROCK scopes",frame.sample.frameIndex,static_cast<unsigned>(firing));
    if(pressed)spdlog::info("Reload tap: hand={} sequence={}",static_cast<unsigned>(firing),lastTapSequence_);
    inputSeen_=true;
    std::uint32_t count{};
    if(!native_.count(binding_.weaponForm,count))return fail("native equipped ammunition unavailable",slide);
    if(count!=lastCount_)spdlog::info("Reload native count: {} -> {} magazinePhase={} chamber={} locked={}",lastCount_,count,static_cast<unsigned>(magazine_.phase()),chambered_,slide.locked());
    const bool manualBolt=slide.mechanism()==Mechanism::ManualBolt;
    const bool shot=count<lastCount_;
    if(shot) {
        if(chambers_.count()&&!chambers_.consumeTo(count))return fail("native count exceeds physical chamber state",slide);
        slide.shot();
        if(chamberlessFeed_){chambered_=spentCase_=false;}
        else if(manualBolt){chambered_=false;spentCase_=true;cycleArmed_=feedOnClose_=false;}
        else if(openBolt_) {
            chambered_=false;
            input::RawWandButtonState trigger;
            const bool held=api_.input->getRawWandButtonState(api_.slide.owner,firing,33,&trigger)==Status::Ok&&trigger.available&&trigger.sampleAgeMilliseconds<=100&&trigger.held;
            if(!count&&held)slide.releaseLock();else slide.lockOpen();
        }else chambered_=feedPresent()&&count>0;
    }
    lastCount_=count;
    // A positive load rearms last-round catching. Explicitly releasing an
    // empty catch stays closed until a new load or a fresh manual rack.
    if(count>0)emptyLatched_=false;
    if(!chamberlessFeed_&&!openBolt_&&!manualBolt&&slide.catchesLastShot()&&shot&&count==0&&!emptyLatched_) {
        slide.lockOpen();emptyLatched_=true;manualLock_=false;chambered_=false;feedOnClose_=false;
        spdlog::info("Reload: last shot; full slide/barrel group locked open");
    }
    weaponparts::SourcePose anchor;
    if(api_.slide.parts->querySourcePose(api_.slide.owner,kReloadWeaponSlot,binding_.generation,binding_.anchorKey,&anchor)!=Status::Ok||!validTransform(anchor.world))return fail("magazine weapon frame unavailable",slide);
    traceWeaponWorld_=anchor.world;
    hands::HandFrame hand;
    const bool handValid=api_.slide.hands->getHandFrame(api_.slide.owner,magazineHand_,&hand)==Status::Ok&&handMatches(hand,frame)&&(magazineHand_==Hand::Left||supportsRightMagazine());
    if(pressed)traceMagazine("reload-tap",true);
    float soundExtractionBefore=native_.extractionProgress();
    if(!updateMountedMagazine(frame,anchor.world,hand,handValid,magazineHand_==Hand::Left?leftPalm:rightPalm))return fail("installed magazine grip or retained extraction failed",slide);
    constexpr float manualRemovalThreshold=.5f; // small intentional outward pull, in game units
    const bool manualPull=slide.magazineRelease()==MagazineRelease::Manual&&mountedHeld_&&mountedOriginValid_&&mountedPullDistance_>=manualRemovalThreshold;
    if((pressed||manualPull)&&!unitLoading()&&!openingFeedAccess_&&!slide.held()) {
        if(pressed&&!openBolt_&&slide.locked()&&!slide.notched()&&(inserted_||manualLock_||magazine_.phase()!=MagazinePhase::Seated)&&!mountedHeld_) {
            slide.releaseLock();manualLock_=false;emptyLatched_=true;
            if(slide.mechanism()==Mechanism::ChargingHandle&&slide.progress()<=.001f)soundEvent(SoundTrigger::BoltRelease);
            feedOnClose_=feedPresent()&&lastCount_>0;
            spdlog::info("Reload: captured button slide release; feed={}",feedOnClose_);
        }else if(magazine_.phase()==MagazinePhase::Seated&&(manualPull||(pressed&&slide.magazineRelease()==MagazineRelease::Button))) {
            const auto retained=chambered_?1u:0u;
            if(!native_.fill(binding_.weaponForm,retained))return fail("native magazine removal failed",slide);
            if(!native_.startDrop(count-retained)) {
                if(!native_.fill(binding_.weaponForm,count))spdlog::error("Magazine extraction failed and native count could not be restored");
                return fail("native magazine extraction failed",slide);
            }
            magazine_.eject();feedOnClose_=false;inserted_=false;lastCount_=retained;
            soundExtractionBefore=0;
            if(mountedHeld_) {
                insertedHold_=false; // transfer the existing authored hold to withdrawal
                withdrawing_=true;withdrawalDistance_=handoffSeconds_=0;
                const auto raw=compose(inverse(anchor.world),hand.transform);if(manualPull)withdrawalStart_=mountedOrigin_;else std::copy_n(raw.translate,3,withdrawalStart_.begin());
                if(!native_.retainDrop(0,true))return fail("retained magazine extraction could not start",slide);
                spdlog::info("Reload: magazine unlocked into held extraction rail; rounds={}",count-retained);
                traceMagazine("rail-unlocked");
            }else if(!clearMountedTargets())return fail("installed magazine targets could not clear",slide);
            soundGate_.reset();soundEvent(SoundTrigger::MagazineRelease);
            spdlog::info("Reload: magazine removed; retained chamber={}; draw from pouch or recover a magazine",retained);
        }
    }
    loadingAccessOpen_=(!openingFeedAccess_&&!(unitLoading()&&manualBolt&&!profile_->loadWhileClosed))||slide.progress()>=.95f;
    loadingProgress_=-1;
    if(!updateMagazine(frame,anchor.world,hand,handValid,pouchGrab))return fail("physical magazine handoff or guide failed",slide);
    if(!updateLoadingParts())return fail("loading part drive unavailable",slide);
    if(handLease_)slide.yieldFingerPose(magazineHand_);
    const bool wasLocked=slide.locked();
    if(slide.acceptsSlap())for(const auto side:{Hand::Left,Hand::Right}) {
        grab::HandInteractionState state;
        const bool free=side!=firing&&api_.grab->getHandInteractionState(api_.slide.owner,side,&state)==Status::Ok&&handoffAvailable(state,frame,side);
        const auto* palm=free?(side==Hand::Left?rawLeftPalm:rawRightPalm):nullptr;
        if(slide.slapContact(frame,side,palm)){soundEvent(SoundTrigger::BoltRelease);manualLock_=false;emptyLatched_=true;spdlog::info("Reload: free-palm slap closed operating part");}
    }
    slide.allowNotch(lastCount_==0);
    slide.allowManualUnlock(unitLoading()||(feedPresent()&&lastCount_>0));
    const auto roundsInMagazine=feedPresent()?lastCount_-(chambered_&&lastCount_?1u:0u):0u;
    slide.payload(roundsInMagazine>0,feedOnClose_&&roundsInMagazine>0);
    auto update=slide.update(frame,rawLeftPalm,rawRightPalm);
    if(slide.notched()){manualLock_=true;emptyLatched_=true;}
    if(update.event==SlideEvent::Failed){if(wasLocked)slide.lockOpen();auto failure=fail(update.reason,slide);failure.status=update.status;return failure;}
    if(!slide.bound())return fail("slide control interrupted physical reload",slide);
    // Returned acknowledges the previous submitted closed pose. Feed before
    // handling a new pull in this frame so a continuous grab can cycle again,
    // even when the player immediately reverses at the forward stop.
    if(update.event==SlideEvent::Returned) {
        if(!chamberlessFeed_&&!openBolt_&&(feedOnClose_||(manualBolt&&cycleArmed_&&feedPresent()&&lastCount_>0))) {
            chambered_=true;inserted_=false;spdlog::info("Reload: completed cycle chambered a round");
        }
        feedOnClose_=cycleArmed_=false;if(!spentCase_)slide.cocked();
    }
    const bool rack=slide.takeRack(),eject=slide.takeEject();
    // The lever is the only release for a cell. This transfers its complete
    // remaining charge through the normal physical-container transaction.
    if(chambers_.count()&&eject) {
        // Capacity-only modifiers keep their native loaded count. On opening,
        // rounds beyond the physical sockets return to reserve, rather than
        // refusing the weapon or creating fictitious extra case meshes.
        const auto surplus=chambers_.surplus();
        if(surplus) {
            if(!native_.fill(binding_.weaponForm,lastCount_-surplus))return fail("chamber surplus count unavailable",slide);
            if(!native_.returnChamberSurplus(surplus)) {
                if(!native_.fill(binding_.weaponForm,lastCount_))spdlog::error("Chamber surplus transfer failed and count could not be restored");
                return fail("chamber surplus transfer failed",slide);
            }
            chambers_.extractSurplus();lastCount_-=surplus;
        }
        for(unsigned i=0;i<chambers_.count();++i) {
            const auto content=chambers_.at(i);if(content==ChamberFeed::Content::Empty)continue;
            const bool live=content==ChamberFeed::Content::Live;
            ChamberEjectionPlacement origin;
            const auto* motion=slide.presentationProfile();
            if(!motion)return fail("chamber operating profile unavailable",slide);
            const auto& path=chamberProfiles_[i].chambers[i].path;
            const auto part=std::find_if(motion->tracks.begin(),motion->tracks.end(),[&](const auto& track){return track.runtimePath==path;});
            if(part==motion->tracks.end())return fail("chamber motion source unavailable",slide);
            const auto index=static_cast<unsigned>(part-motion->tracks.begin());
            const auto current=transform(sampleSlide(*motion,index,slide.progress()));
            const auto ejectionFrame=compose(anchor.world,current);std::copy_n(ejectionFrame.translate,3,origin.positionGame.begin());
            const auto localDelta=compose(current,inverse(transform(sampleSlide(*motion,index,0))));
            const auto worldDelta=compose(compose(anchor.world,localDelta),inverse(anchor.world));std::copy_n(worldDelta.rotate,9,origin.rotationDelta.begin());
            if(live&&!native_.fill(binding_.weaponForm,lastCount_-1))return fail("chamber extraction count unavailable",slide);
            if(!native_.ejectChamber(binding_.weaponForm,live?ChamberEjection::LiveRound:ChamberEjection::SpentCase,&origin)) {
                if(live&&!native_.fill(binding_.weaponForm,lastCount_))spdlog::error("Chamber ejection failed and count could not be restored");
                return fail("physical chamber ejection failed",slide);
            }
            chambers_.extract(i);if(live)--lastCount_;
        }
    }
    if(openingFeedAccess_&&!chambers_.count()&&eject&&magazine_.phase()==MagazinePhase::Seated) {
        const auto charge=lastCount_;
        if(!native_.fill(binding_.weaponForm,0))return fail("load removal count unavailable",slide);
        if(!native_.startDrop(charge)) {
            if(!native_.fill(binding_.weaponForm,charge))spdlog::error("Load extraction failed and charge could not be restored");
            return fail("load extraction failed",slide);
        }
        magazine_.eject();lastCount_=0;chambered_=spentCase_=inserted_=feedOnClose_=false;
        soundExtractionBefore=0;
        if(mountedHeld_) {
            insertedHold_=false;withdrawing_=true;withdrawalDistance_=handoffSeconds_=0;
            const auto raw=compose(inverse(anchor.world),hand.transform);std::copy_n(raw.translate,3,withdrawalStart_.begin());
            if(!native_.retainDrop(0,true))return fail("held load extraction could not start",slide);
        }else if(!clearMountedTargets())return fail("installed load targets could not clear",slide);
        soundGate_.reset();soundEvent(SoundTrigger::MagazineRelease);
        spdlog::info("Reload: opening action ejected load with {} rounds",charge);
    }
    if(!chamberlessFeed_&&(manualBolt?eject:rack)&&(chambered_||spentCase_)) {
        const auto kind=chambered_?ChamberEjection::LiveRound:ChamberEjection::SpentCase;
        if(!native_.count(binding_.weaponForm,count)||(chambered_&&!count))return fail("manual chamber ejection count unavailable",slide);
        // A live ejection creates a recoverable item. Debit first so a failed
        // native count write cannot leave both that item and a loaded round.
        if(chambered_&&!native_.fill(binding_.weaponForm,count-1))return fail("manual live-round removal failed",slide);
        if(!native_.ejectChamber(binding_.weaponForm,kind)) {
            if(chambered_&&!native_.fill(binding_.weaponForm,count))spdlog::error("Live round spawn rejected and chamber count could not be restored");
            return fail("manual chamber ejection failed",slide);
        }
        if(chambered_)lastCount_=count-1;
        chambered_=false;spentCase_=false;
        spdlog::info("Reload: ejected {} at authored progress; rounds={}",kind==ChamberEjection::LiveRound?"live cartridge":"spent case",lastCount_);
    }
    if(rack&&!chamberlessFeed_) {
        cycleArmed_=!openBolt_;feedOnClose_=!openBolt_&&feedPresent()&&lastCount_>0;
        if(!chamberlessFeed_&&!openBolt_&&!manualBolt&&slide.catchesLastShot()&&!slide.usesSlap()&&(!feedOnClose_||unitLoading())&&!wasLocked) {
            slide.lockOpen();manualLock_=true;emptyLatched_=true;
            spdlog::info("Reload: full manual pull on empty weapon; catch held until release");
        }
    }
    if(!chamberlessFeed_&&!openBolt_&&wasLocked&&!slide.locked()&&feedPresent()&&lastCount_>0){feedOnClose_=true;manualLock_=false;spdlog::info("Reload: manual pull released slide catch");}
    const bool absent=magazine_.phase()!=MagazinePhase::Seated;
    const auto collision=updateMagazineCollision();
    if(collision!=Status::Ok)return fail("installed magazine collision lease rejected",slide,static_cast<unsigned>(collision));
    if(!chambers_.count())native_.payload(roundsInMagazine>0);
    const auto beforeReference=native_.extractedReference();
    if(!native_.present(anchor.world,absent,frame.deltaSeconds))return fail("magazine visual scene changed",slide);
    if(chambers_.count())native_.showChambers(chambers_);
    if(native_.extractedReference()!=beforeReference)traceMagazine("loose-reference-created");
    soundCross(SoundTrigger::Extraction,soundExtractionBefore,native_.extractionProgress());
    if(manualBefore||slide.held()||update.event==SlideEvent::Returned){
        soundCross(SoundTrigger::Opening,soundSlideBefore,slide.progress());soundCross(SoundTrigger::Closing,soundSlideBefore,slide.progress());
    }
    if(sounds_){
        input::RawWandButtonState trigger;
        const auto status=api_.input->getRawWandButtonState(api_.slide.owner,firing,33,&trigger);
        const bool available=status==Status::Ok&&trigger.available&&trigger.availabilityReason==input::InputAvailabilityReason::Available&&trigger.sampleAgeMilliseconds<=100;
        if(!available)dryArmed_=false;
        else if(!trigger.held){dryArmed_=true;if(openBolt_&&slide.firingCycle())slide.lockOpen();}
        else if(dryArmed_){dryArmed_=false;
            if(openBolt_&&!lastCount_&&!slide.held()&&slide.progress()<=.001f){slide.releaseLock();soundEvent(SoundTrigger::DryFire);}
            else if(!openBolt_&&(chamberlessFeed_?!lastCount_:(!wasChambered&&!chambered_))&&!slide.held())soundEvent(SoundTrigger::DryFire);
        }
    }
    capture.flags=reloadGestureFlags(firingBlocked(slide));
    if(api_.input->setReloadGesture(api_.slide.owner,&capture)!=Status::Ok)return fail("physical reload trigger gate rejected",slide);
    const auto savedAmmo=ammo();
    const auto flags=(savedAmmo.chambered?Chamber:0u)|(savedAmmo.magazinePresent?Installed:0u)|(spentCase_?SpentCase:0u)|
        (manualLock_?ManualCatch:0u)|(inserted_?NeedsCycle:0u)|(slide.locked()?CatchOpen:0u)|(chambers_.count()?chambers_.storedFlags():0u);
    if(!native_.saveAmmunition(savedAmmo.magazine,flags,slide.savedMechanism()))return fail("magazine ammunition state could not be recorded",slide);
    if(slide.presentationProfile())native_.capturePresentation(*slide.presentationProfile(),slide.presentationTrackKeys(),slide.presentationDrives());
    return update;
}
void ReloadDriver::soundPlay(std::size_t i) noexcept {
    if(!sounds_||i>=sounds_->cues.size()||!soundForms_[i])return;
    if(!native_.playSound(soundForms_[i],sounds_->cues[i].gain)&&!(soundFailures_&(1ull<<i))){
        soundFailures_|=1ull<<i;spdlog::warn("Reload sound playback failed cue={} descriptor={:08X}",sounds_->cues[i].id,soundForms_[i]);
    }
}
void ReloadDriver::soundEvent(SoundTrigger trigger) noexcept {
    if(!sounds_)return;
    if(trigger==SoundTrigger::BoltRelease&&std::none_of(sounds_->cues.begin(),sounds_->cues.end(),[](const auto& c){return c.trigger==SoundTrigger::BoltRelease&&c.descriptor.localId;}))trigger=SoundTrigger::Closing;
    for(std::size_t i=0;i<sounds_->cues.size();++i)if(sounds_->cues[i].enabled&&sounds_->cues[i].trigger==trigger){
        soundPlay(i);
        // A slap/catch and its following movement must not play the same
        // borrowed closing sample twice.
        if(trigger==SoundTrigger::BoltRelease||trigger==SoundTrigger::Closing)
            for(std::size_t j=0;j<sounds_->cues.size();++j)if(sounds_->cues[j].trigger==SoundTrigger::Closing&&sounds_->cues[j].descriptor==sounds_->cues[i].descriptor)soundGate_.mark(j);
    }
}
void ReloadDriver::soundCross(SoundTrigger trigger,float before,float after) noexcept {
    if(sounds_)for(std::size_t i=0;i<sounds_->cues.size();++i)if(sounds_->cues[i].trigger==trigger&&soundGate_.cross(i,sounds_->cues[i],before,after))soundPlay(i);
}
}
