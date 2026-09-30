#include "ReloadDriver.h"
#include "Admission.h"
#include "AmmoPouch.h"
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
bool ReloadDriver::bind(const MagazineProfile& profile,const SlideBinding& binding,std::span<const weaponparts::SourceV1> sources,const SoundProfile* sounds) {
    if(!clear())return false;
    magazineSources_[0]=resolveSource(profile.fullPath,binding.weaponForm,binding.generation,sources);
    magazineSources_[1]=profile.sharedBody?magazineSources_[0]:resolveSource(profile.emptyPath,binding.weaponForm,binding.generation,sources);
    if(!magazineSources_[0]||!magazineSources_[1])return false;
    std::uint32_t count{};
    if(!native_.count(binding.weaponForm,count)||!native_.bindMagazine(profile,api_.slide.owner,*api_.slide.parts,binding.weaponForm,binding.generation,sources))return false;
    profile_=&profile;binding_=binding;lastCount_=count;chambered_=count>0;
    sounds_=sounds;
    if(sounds_)for(std::size_t i=0;i<sounds_->cues.size();++i)if(sounds_->cues[i].enabled){
        soundForms_[i]=native_.soundForm(sounds_->cues[i].descriptor);
        if(!soundForms_[i])spdlog::warn("Reload sound descriptor unavailable: {} {}:{:06X}",sounds_->cues[i].id,sounds_->cues[i].descriptor.plugin,sounds_->cues[i].descriptor.localId);
    }
    spdlog::info("Reload ready: capacity={} loaded={} grip={} magazine={:06X}; firing-hand reload button eject/release, saved-hand insertion",profile.capacity,count,profile.gripId,profile.record.localId);
    return true;
}
bool ReloadDriver::clearHand() noexcept {
    const auto owner=api_.slide.owner;
    if(handLease_&&cleared(api_.animation->clearHandVisualAuthorityV1(owner,magazineHand_)))handLease_=false;
    if(targetLease_&&cleared(api_.grab->clearHeldObjectTarget(owner,magazineHand_)))targetLease_=false;
    if(contactLease_&&cleared(api_.contacts->clearContacts(owner)))contactLease_=false;
    return !handLease_&&!targetLease_&&!contactLease_;
}
bool ReloadDriver::clear() noexcept {
    sounds_=nullptr;soundGate_.reset();soundForms_.fill(0);soundFailures_=0;dryArmed_=false;soundInsertion_=0;
    profile_=nullptr;native_.clear();magazine_.reset();
    bool ok=clearHand();
    if(magazineCollisionLease_) {
        if(cleared(api_.partCollision->clearCollisionSuppression(api_.slide.owner)))magazineCollisionLease_=false;
        else ok=false;
    }
    if(magazineCommand_) {
        const auto status=api_.grab->v1_2.v1_1.v1.cancelInteractionCommandV1(api_.slide.owner,magazineCommand_);
        if(cleared(status)||status==Status::RequestNotFound)magazineCommand_=0;
        else ok=false;
    }
    if(!magazineCommand_){magazineReference_=0;releasingMagazine_=false;}
    if(rightGate_&&cleared(api_.input->v1_1.v1.clearHandInputSuppressionV1(api_.slide.owner,gateHand_)))rightGate_=false;
    if(inputLease_&&cleared(api_.input->clearReloadInput(api_.slide.owner)))inputLease_=false;
    if(paperLease_) {
        const auto status=api_.slide.paper->clear(api_.slide.paperOwner);
        if(status==paper::api::PaperResultV1::Ok||status==paper::api::PaperResultV1::UnknownOwner)paperLease_=false;
    }
    lastRawInput_.fill(0);inputSeen_=reloadArmed_=emptyLatched_=chambered_=feedOnClose_=inserted_=manualLock_=spentCase_=cycleArmed_=false;
    return ok&&!rightGate_&&!inputLease_&&!paperLease_;
}
bool ReloadDriver::gate(const core::SnapshotV1& frame,Hand hand,std::uint32_t flags) noexcept {
    input::HandInputSuppressionRequestV1 request;request.hand=hand;request.flags=flags;request.leaseFrames=2;
    request.worldGeneration=frame.worldGeneration;request.skeletonGeneration=frame.skeletonGeneration;request.providerGeneration=frame.providerGeneration;
    if(api_.input->v1_1.v1.setHandInputSuppressionV1(api_.slide.owner,&request)!=Status::Ok)return false;
    gateHand_=hand;rightGate_=true;return true;
}
bool ReloadDriver::handPose(const core::SnapshotV1& frame,const Transform& magazineWorld) {
    // ROCK owns the real held object and grip-button release. Do not reserve
    // the hand or suppress grab edges: that would make a supplied mag undroppable.
    animation::HandVisualAuthorityRequestV1 pose;pose.hand=magazineHand_;pose.flags=3;pose.priority=100;
    pose.fingerLocalTransformMask=32767;pose.worldTransform=compose(magazineWorld,magazineHand(*profile_,magazineHand_));
    const auto& fingers=magazineHand_==Hand::Right?profile_->rightGrip.fingers:profile_->fingers;
    std::copy(fingers.begin(),fingers.end(),pose.fingerLocalTransforms);
    pose.leaseFrames=2;pose.worldGeneration=frame.worldGeneration;pose.skeletonGeneration=frame.skeletonGeneration;pose.providerGeneration=frame.providerGeneration;
    if(api_.animation->setHandVisualAuthorityV1(api_.slide.owner,&pose)!=Status::Ok)return false;
    handLease_=true;return true;
}
bool ReloadDriver::updateMagazine(const core::SnapshotV1& frame,const Transform& weaponWorld,const hands::HandFrameV1& hand,bool handValid,bool pouchGrab) {
    auto& grabApi=api_.grab->v1_2.v1_1.v1;const auto owner=api_.slide.owner;
    grab::HandInteractionStateV1 held;
    if(grabApi.getHandInteractionStateV1(owner,magazineHand_,&held)!=Status::Ok||!(held.flags&1)||
        held.worldGeneration!=frame.worldGeneration||held.skeletonGeneration!=frame.skeletonGeneration||held.providerGeneration!=frame.providerGeneration||
        held.frameIndex>frame.frameIndex||frame.frameIndex-held.frameIndex>1)return false;
    if(magazineCommand_) {
        grab::InteractionCommandResultV1 result;
        if(grabApi.getInteractionCommandResultV1(owner,magazineCommand_,&result)!=Status::Ok)return false;
        if(result.state==grab::InteractionCommandStateV1::Queued)return true;
        if(result.state!=grab::InteractionCommandStateV1::Succeeded||result.targetFormId!=magazineReference_) {
            spdlog::warn("Magazine handoff rejected: command={} state={} failure={} ref={:08X}",magazineCommand_,static_cast<unsigned>(result.state),static_cast<unsigned>(result.failure),magazineReference_);
            magazineCommand_=0;return false;
        }
        if(held.frameIndex<result.frameIndex)return true;
        magazineCommand_=0;
        if(releasingMagazine_) {
            if((held.flags&(1u<<3))&&held.targetFormId==magazineReference_)return false;
            const auto loaded=profile_->capacity+(chambered_?1u:0u);
            if(!native_.consumeMagazine(magazineReference_)||!native_.fill(binding_.weaponForm,loaded))return false;
            magazineReference_=0;releasingMagazine_=false;magazine_.seat();inserted_=!chambered_;emptyLatched_=false;lastCount_=loaded;
            soundEvent(SoundTrigger::MagazineSeated);soundInsertion_=0;
            if(!clearHand())return false;
            spdlog::info("Reload: physical magazine seated; magazine={} chamber={} total={}; {}",profile_->capacity,chambered_,loaded,chambered_?"ready to fire":"rack or release slide");
            return true;
        }
        if(!handValid||held.targetFormId!=magazineReference_||!(held.flags&(1u<<3)))return false;
        magazine_.supply(*profile_,compose(inverse(weaponWorld),hand.transform),magazineHand_);
        soundEvent(SoundTrigger::MagazineGrab);soundInsertion_=0;
        spdlog::info("Reload: physical magazine held ref={:08X} body={} grip={}",magazineReference_,held.primaryBodyId,held.gripSequence);
        if(!magazine_.carried())magazineReference_=0; // Spare drawn before ejection: normal world grip owns it.
    }
    if(magazine_.carried()&&(!(held.flags&(1u<<3))||held.targetFormId!=magazineReference_)) {
        spdlog::info("Reload: magazine released to world ref={:08X}",magazineReference_);
        magazineReference_=0;magazine_.dropped();return clearHand();
    }
    if((magazine_.phase()==MagazinePhase::Waiting||magazine_.phase()==MagazinePhase::Seated)&&handValid) {
        if(pouchGrab&&!pouchHandFree(held))spdlog::info("Ammo pouch draw ignored: supply hand unavailable flags={:08X} ref={:08X}",held.flags,held.targetFormId);
        Transform recovered;
        if(magazine_.phase()==MagazinePhase::Waiting&&(held.flags&(1u<<3))&&native_.magazinePose(held.targetFormId,recovered)) {
            // Published interaction state may still describe a released grab.
            // Confirm live ownership before adopting it or logging recovery.
            grab::v1_3::HeldObjectPose live;
            const auto status=api_.grab->getHeldObjectPose(owner,magazineHand_,&live);
            if(status==Status::HandUnavailable)return clearHand();
            if(status!=Status::Ok||live.referenceFormId!=held.targetFormId||live.gripSequence!=held.gripSequence)return false;
            magazineReference_=held.targetFormId;magazine_.supply(*profile_,compose(inverse(weaponWorld),hand.transform),magazineHand_);
            soundEvent(SoundTrigger::MagazineGrab);soundInsertion_=0;
            spdlog::info("Reload: recovered compatible magazine ref={:08X}",magazineReference_);
        }else if(pouchGrab&&pouchHandFree(held)) {
            const auto desired=compose(hand.transform,inverse(magazineHand(*profile_,magazineHand_)));
            magazineReference_=native_.spawnMagazine(desired);if(!magazineReference_)return false;
            grab::ForceGrabRequestV1 request;request.hand=magazineHand_;request.targetFormId=magazineReference_;request.maxDistanceGame=128;
            request.worldGeneration=frame.worldGeneration;request.skeletonGeneration=frame.skeletonGeneration;request.providerGeneration=frame.providerGeneration;
            if(grabApi.requestForceGrabV1(owner,&request,&magazineCommand_)!=Status::RequestQueued||!magazineCommand_)return false;
            spdlog::info("Ammo pouch: matching magazine drawn ref={:08X}; grab command={}",magazineReference_,magazineCommand_);
            return true;
        }
    }
    if(!magazine_.carried()){soundInsertion_=0;return true;}
    Transform actualWorld;
    if(!handValid||!native_.magazinePose(magazineReference_,actualWorld))return false;
    grab::v1_3::HeldObjectPose physical;
    const auto physicalStatus=api_.grab->getHeldObjectPose(owner,magazineHand_,&physical);
    if(physicalStatus==Status::HandUnavailable){magazineReference_=0;magazine_.dropped();return clearHand();}
    if(physicalStatus!=Status::Ok||physical.referenceFormId!=magazineReference_||physical.gripSequence!=held.gripSequence||!validTransform(physical.rootWorld))return false;
    const auto actualLocal=compose(inverse(weaponWorld),physical.rootWorld),raw=compose(inverse(weaponWorld),hand.transform);
    const auto before=magazine_.phase();magazine_.move(*profile_,raw,&actualLocal,!native_.dropping());
    const bool inserting=magazine_.phase()==MagazinePhase::Rail||magazine_.phase()==MagazinePhase::Seating;
    if(inserting){
        float distance=0;for(int i=0;i<3;++i)distance+=(actualLocal.translate[i]-profile_->seat.translate[i])*profile_->outward[i];
        const float progress=1-std::clamp(distance/profile_->travel,0.f,1.f);
        soundCross(SoundTrigger::Insertion,soundInsertion_,progress);soundInsertion_=progress;
    }else {soundCross(SoundTrigger::Insertion,soundInsertion_,0);soundInsertion_=0;}
    if(inserting) {
        // Suppress the exact held body set, without releasing or replacing its
        // grab constraint. ROCK applies this after our callback, before physics.
        storage::TargetV1 contact;contact.hand=magazineHand_;contact.gripSequence=held.gripSequence;
        contact.reference.referenceFormId=magazineReference_;
        contact.reference.worldGeneration=frame.worldGeneration;
        contact.reference.skeletonGeneration=frame.skeletonGeneration;
        contact.reference.providerGeneration=frame.providerGeneration;
        const auto status=api_.contacts->suppressContacts(owner,&contact);
        if(status!=Status::Ok){spdlog::warn("Magazine contact suppression rejected status={} ref={:08X} grip={}",static_cast<unsigned>(status),magazineReference_,held.gripSequence);return false;}
        contactLease_=true;
    }else if(contactLease_) {
        if(!cleared(api_.contacts->clearContacts(owner)))return false;
        contactLease_=false;
    }
    if(before!=magazine_.phase())spdlog::info("Reload: magazine phase {} -> {} ref={:08X} contacts={}",static_cast<unsigned>(before),static_cast<unsigned>(magazine_.phase()),magazineReference_,inserting?"suppressed":"normal");
    grab::v1_3::HeldObjectTarget target;target.hand=magazineHand_;target.referenceFormId=magazineReference_;target.gripSequence=held.gripSequence;
    if(grabApi.getSample(owner,&target.sample)!=Status::Ok)return false;
    target.rootWorld=compose(weaponWorld,magazine_.pose());
    // The contact lease covers every collision during insertion. Do not also
    // request weapon pairs: that separate filter can reject and release a grab.
    const auto status=api_.grab->setHeldObjectTarget(owner,&target);
    if(status==Status::HandUnavailable) {
        // The provider publication can precede this frame's physical release.
        // Never turn an ordinary grip release into a stopped reload session.
        magazineReference_=0;magazine_.dropped();return clearHand();
    }
    if(status!=Status::Ok){spdlog::warn("Magazine drive rejected status={} ref={:08X}",static_cast<unsigned>(status),magazineReference_);return false;}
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
            grab::ForceReleaseRequestV1 release;release.hand=magazineHand_;release.targetFormId=magazineReference_;
            release.flags=static_cast<std::uint32_t>(grab::ForceReleaseFlagV1::RequireMatchingTarget)|static_cast<std::uint32_t>(grab::ForceReleaseFlagV1::ImmediateCollisionRestore);
            release.worldGeneration=frame.worldGeneration;release.skeletonGeneration=frame.skeletonGeneration;release.providerGeneration=frame.providerGeneration;
            if(grabApi.requestForceReleaseV1(owner,&release,&magazineCommand_)!=Status::RequestQueued||!magazineCommand_)return false;
            releasingMagazine_=true;
        }
    }
    return true;
}
SlideUpdate ReloadDriver::fail(const char* reason,SlideDriver& slide,std::uint32_t status) noexcept {
    slide.clear();clear();slide.externalControl(false);
    return {SlideEvent::Failed,reason,status};
}
SlideUpdate ReloadDriver::update(const core::SnapshotV1& frame,const paper::api::PaperRuntimeStateV1& paperState,SlideDriver& slide,bool pouchGrab) {
    if(!profile_)return slide.update(frame,paperState);
    const float soundSlideBefore=slide.progress();const bool manualBefore=slide.held()||slide.active();const bool wasChambered=chambered_;
    Hand firing{};
    if(api_.slide.weapon->getPrimaryHandV1(api_.slide.owner,&firing)!=Status::Ok||(firing!=Hand::Right&&firing!=Hand::Left))
        return fail("physical firing hand unavailable",slide);
    if(rightGate_&&gateHand_!=firing) {
        if(!cleared(api_.input->v1_1.v1.clearHandInputSuppressionV1(api_.slide.owner,gateHand_)))return fail("firing hand gate transfer failed",slide);
        rightGate_=false;
    }
    if(!magazine_.carried()&&!magazineCommand_) {
        const auto supply=firing==Hand::Right?Hand::Left:Hand::Right;
        if(supply!=magazineHand_) {if(!clearHand())return fail("magazine hand transfer failed",slide);magazineHand_=supply;}
    }
    paper::physical_reload::v2::Request request;request.weaponFormId=binding_.weaponForm;request.weaponGenerationKey=binding_.generation;
    if(slide.mechanism()==Mechanism::ManualBolt)request.flags=static_cast<std::uint32_t>(paper::physical_reload::v2::Flag::ManualCycle);
    request.observedFrame=paperState.frameIndex;request.worldGeneration=frame.worldGeneration;request.skeletonGeneration=frame.skeletonGeneration;
    request.rockProviderGeneration=frame.providerGeneration;request.paperProviderGeneration=paperState.paperProviderGeneration;
    const auto paperResult=api_.slide.paper->acquire(api_.slide.paperOwner,&request);
    if(paperResult!=paper::api::PaperResultV1::Ok) {
        paper::physical_reload::v2::State lease;
        const auto read=api_.slide.paper->read(api_.slide.paperOwner,&lease);
        spdlog::warn("Reload PAPER rejected: result={} stateFlags={:08X} frame={} observed={} leaseRead={} active={} owner={} expires={}",
            static_cast<unsigned>(paperResult),paperState.statusFlags,frame.frameIndex,paperState.frameIndex,static_cast<unsigned>(read),lease.active,lease.owner,lease.expiresAfterFrame);
        return fail("PAPER declined physical reload session",slide,static_cast<std::uint32_t>(paperResult));
    }
    paperLease_=true;
    input::v1_2::ReloadInputRequest capture;capture.weaponFormId=binding_.weaponForm;capture.weaponGenerationKey=binding_.generation;
    // Match ROCK's firing-hand reload/scope routing, not the supply hand.
    // In the tested right-hand Glock setup this is physical right A (button 7).
    capture.hand=firing;
    if(api_.input->v1_1.v1.getSample(api_.slide.owner,&capture.sample)!=Status::Ok||api_.input->setReloadInput(api_.slide.owner,&capture)!=Status::Ok)
        return fail("firing-hand reload input lease unavailable",slide);
    inputLease_=true;input::v1_2::ReloadInputState button;
    if(api_.input->getReloadInput(api_.slide.owner,&button)!=Status::Ok||!button.active||button.owner!=api_.slide.owner||button.hand!=capture.hand)return fail("firing-hand reload input lease lost",slide);
    // Input 1.2 owns the game's reload routing, but its press stream is intentionally
    // drained during any SuppressOpenVrGameInput lease (including our right
    // firing gate). The published raw level remains physical. Require release
    // after acquisition/unavailable input; never replay a held UI button.
    bool pressed=false;
    for(std::size_t index=0;index<2;++index) {
        const auto physical=index==0?Hand::Left:Hand::Right;
        input::RawWandButtonStateV1 raw;
        const auto status=api_.input->v1_1.v1.getRawWandButtonStateV1(api_.slide.owner,physical,7,&raw);
        const bool available=status==Status::Ok&&raw.available&&raw.availabilityReason==input::InputAvailabilityReasonV1::Available&&raw.sampleAgeMilliseconds<=100;
        const auto signature=(available?1u:0u)|(raw.held?2u:0u)|(static_cast<std::uint32_t>(raw.availabilityReason)<<2)|(static_cast<std::uint32_t>(status)<<8);
        if(!inputSeen_||signature!=lastRawInput_[index]) {
            spdlog::info("Reload input: hand={} rawAvailable={} held={} reason={} status={} ageMs={} captureHand={} captureHeld={} pressSeq={} rightGate={}",
                index==0?"left-X":"right-A",available,raw.held,static_cast<unsigned>(raw.availabilityReason),static_cast<unsigned>(status),raw.sampleAgeMilliseconds,
                static_cast<unsigned>(button.hand),button.held,button.pressSequence,rightGate_);
            lastRawInput_[index]=signature;
        }
        if(physical==capture.hand) {
            if(!available)reloadArmed_=false;
            else if(!raw.held)reloadArmed_=true;
            else if(reloadArmed_){pressed=true;reloadArmed_=false;}
        }
    }
    if(!inputSeen_)spdlog::info("Reload ownership active: frame={} PAPER flags={:08X} input owner={} hand={}",frame.frameIndex,paperState.statusFlags,button.owner,static_cast<unsigned>(button.hand));
    inputSeen_=true;
    std::uint32_t count{};
    if(!native_.count(binding_.weaponForm,count))return fail("native equipped ammunition unavailable",slide);
    if(count!=lastCount_)spdlog::info("Reload native count: {} -> {} magazinePhase={} chamber={} locked={}",lastCount_,count,static_cast<unsigned>(magazine_.phase()),chambered_,slide.locked());
    const bool manualBolt=slide.mechanism()==Mechanism::ManualBolt;
    if(count<lastCount_) {
        slide.shot();
        if(manualBolt){chambered_=false;spentCase_=true;cycleArmed_=feedOnClose_=false;}
        else chambered_=magazine_.phase()==MagazinePhase::Seated&&count>0;
    }
    lastCount_=count;
    // A positive load rearms last-round catching. Explicitly releasing an
    // empty catch stays closed until a new load or a fresh manual rack.
    if(count>0)emptyLatched_=false;
    if(!manualBolt&&magazine_.phase()==MagazinePhase::Seated&&count==0&&!emptyLatched_) {
        slide.lockOpen();emptyLatched_=true;manualLock_=false;chambered_=false;feedOnClose_=false;
        spdlog::info("Reload: empty magazine; full slide/barrel group locked open");
    }
    if(pressed&&!slide.held()) {
        if(slide.locked()&&(inserted_||manualLock_||magazine_.phase()!=MagazinePhase::Seated)) {
            slide.releaseLock();manualLock_=false;emptyLatched_=true;
            if(slide.mechanism()==Mechanism::ChargingHandle&&slide.progress()<=.001f)soundEvent(SoundTrigger::BoltRelease);
            feedOnClose_=magazine_.phase()==MagazinePhase::Seated&&lastCount_>0;
            spdlog::info("Reload: captured button slide release; feed={}",feedOnClose_);
        }else if(magazine_.phase()==MagazinePhase::Seated) {
            const auto retained=chambered_?1u:0u;
            if(!native_.fill(binding_.weaponForm,retained)||!native_.startDrop(count>retained))return fail("native magazine removal failed",slide);
            magazine_.eject();feedOnClose_=false;inserted_=false;lastCount_=retained;
            soundGate_.reset();soundEvent(SoundTrigger::MagazineRelease);
            spdlog::info("Reload: magazine removed; retained chamber={}; draw from pouch or recover a magazine",retained);
        }
    }
    weaponparts::SourcePoseV1 anchor;
    if(api_.slide.parts->querySourcePose(api_.slide.owner,binding_.generation,binding_.anchorKey,&anchor)!=Status::Ok||!validTransform(anchor.world))return fail("magazine weapon frame unavailable",slide);
    hands::HandFrameV1 hand;
    const bool handValid=api_.slide.hands->getHandFrameV1(api_.slide.owner,magazineHand_,&hand)==Status::Ok&&handMatches(hand,frame)&&(magazineHand_==Hand::Left||supportsRightMagazine());
    if(!updateMagazine(frame,anchor.world,hand,handValid,pouchGrab))return fail("physical magazine handoff or guide failed",slide);
    const bool wasLocked=slide.locked();
    slide.allowManualUnlock(magazine_.phase()==MagazinePhase::Seated&&lastCount_>0);
    const auto roundsInMagazine=magazine_.phase()==MagazinePhase::Seated?lastCount_-(chambered_&&lastCount_?1u:0u):0u;
    slide.payload(roundsInMagazine>0,feedOnClose_&&roundsInMagazine>0);
    auto update=slide.update(frame,paperState);
    if(update.event==SlideEvent::Failed){auto failure=fail(update.reason,slide);failure.status=update.status;return failure;}
    if(!slide.bound())return fail("slide control interrupted physical reload",slide);
    const bool rack=slide.takeRack(),eject=slide.takeEject();
    if((manualBolt?eject:rack)&&(chambered_||spentCase_)) {
        if(!native_.count(binding_.weaponForm,count)||!native_.ejectShell(binding_.weaponForm))return fail("manual shell ejection failed",slide);
        if(chambered_) {if(!count||!native_.fill(binding_.weaponForm,count-1))return fail("manual live-round removal failed",slide);lastCount_=count-1;}
        chambered_=false;spentCase_=false;
        spdlog::info("Reload: manual ejection at authored progress; rounds={}",lastCount_);
    }
    if(rack) {
        cycleArmed_=true;feedOnClose_=magazine_.phase()==MagazinePhase::Seated&&lastCount_>0;
        if(!manualBolt&&!feedOnClose_&&!wasLocked) {
            slide.lockOpen();manualLock_=true;emptyLatched_=true;
            spdlog::info("Reload: full manual pull on empty weapon; catch held until release");
        }
    }
    if(wasLocked&&!slide.locked()&&magazine_.phase()==MagazinePhase::Seated&&lastCount_>0){feedOnClose_=true;manualLock_=false;spdlog::info("Reload: manual pull released slide catch");}
    if(update.event==SlideEvent::Returned) {
        if(feedOnClose_||(manualBolt&&cycleArmed_&&magazine_.phase()==MagazinePhase::Seated&&lastCount_>0)) {
            chambered_=true;inserted_=false;spdlog::info("Reload: completed cycle chambered a round");
        }
        feedOnClose_=cycleArmed_=false;if(!spentCase_)slide.cocked();
    }
    const bool absent=magazine_.phase()!=MagazinePhase::Seated;
    if(absent) {
        weaponparts::v1_2::CollisionSuppression request;
        request.weaponGenerationKey=binding_.generation;
        request.sourceCount=magazineSources_[0]==magazineSources_[1]?1u:2u;
        std::copy_n(magazineSources_.begin(),request.sourceCount,request.sourceKeys);
        if(api_.slide.parts->getSample(api_.slide.owner,&request.sample)!=Status::Ok)return fail("magazine collision sample unavailable",slide);
        const auto status=api_.partCollision->setCollisionSuppression(api_.slide.owner,&request);
        if(status!=Status::Ok)return fail("installed magazine collision suppression rejected",slide,static_cast<std::uint32_t>(status));
        if(!magazineCollisionLease_)spdlog::info("Reload: installed magazine collision disabled sources={},{}; loose magazine collision retained",magazineSources_[0],magazineSources_[1]);
        magazineCollisionLease_=true;
    }else if(magazineCollisionLease_) {
        const auto status=api_.partCollision->clearCollisionSuppression(api_.slide.owner);
        if(!cleared(status))return fail("installed magazine collision restore rejected",slide,static_cast<std::uint32_t>(status));
        magazineCollisionLease_=false;spdlog::info("Reload: seated magazine collision restored");
    }
    const float soundExtractionBefore=native_.extractionProgress();
    native_.payload(roundsInMagazine>0);
    if(!native_.present(anchor.world,absent,frame.deltaSeconds))return fail("magazine visual scene changed",slide);
    soundCross(SoundTrigger::Extraction,soundExtractionBefore,native_.extractionProgress());
    if(manualBefore||slide.held()||update.event==SlideEvent::Returned){
        soundCross(SoundTrigger::Opening,soundSlideBefore,slide.progress());soundCross(SoundTrigger::Closing,soundSlideBefore,slide.progress());
    }
    if(sounds_){
        input::RawWandButtonStateV1 trigger;
        const auto status=api_.input->v1_1.v1.getRawWandButtonStateV1(api_.slide.owner,firing,33,&trigger);
        const bool available=status==Status::Ok&&trigger.available&&trigger.availabilityReason==input::InputAvailabilityReasonV1::Available&&trigger.sampleAgeMilliseconds<=100;
        if(!available)dryArmed_=false;
        else if(!trigger.held)dryArmed_=true;
        else if(dryArmed_){dryArmed_=false;if(!wasChambered&&!chambered_&&!slide.held()&&slide.progress()<=.001f&&slide.boltProgress()<=.001f)soundEvent(SoundTrigger::DryFire);}
    }
    if(!chambered_||slide.active()) {
        if(!gate(frame,firing,static_cast<std::uint32_t>(input::HandInputSuppressionFlagV1::SuppressOpenVrGameInput)))return fail("physical reload firing gate rejected",slide);
    }else if(rightGate_) {
        if(!cleared(api_.input->v1_1.v1.clearHandInputSuppressionV1(api_.slide.owner,gateHand_)))return fail("physical reload firing gate cleanup failed",slide);
        rightGate_=false;
    }
    return update;
}
void ReloadDriver::soundPlay(std::size_t i) noexcept {
    if(!sounds_||i>=sounds_->cues.size()||!soundForms_[i])return;
    if(!native_.playSound(soundForms_[i],sounds_->cues[i].gain)&&!(soundFailures_&(1ull<<i))){
        soundFailures_|=1ull<<i;spdlog::warn("Reload sound playback failed cue={} descriptor={:08X}",sounds_->cues[i].id,soundForms_[i]);
    }
}
void ReloadDriver::soundEvent(SoundTrigger trigger) noexcept {
    if(sounds_)for(std::size_t i=0;i<sounds_->cues.size();++i)if(sounds_->cues[i].enabled&&sounds_->cues[i].trigger==trigger)soundPlay(i);
}
void ReloadDriver::soundCross(SoundTrigger trigger,float before,float after) noexcept {
    if(sounds_)for(std::size_t i=0;i<sounds_->cues.size();++i)if(sounds_->cues[i].trigger==trigger&&soundGate_.cross(i,sounds_->cues[i],before,after))soundPlay(i);
}
}
