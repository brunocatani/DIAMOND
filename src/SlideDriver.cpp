#include "SlideDriver.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace diamond {
using namespace rock::api;
namespace parts=rock::api::weaponparts;
namespace {
    constexpr std::uint32_t group=1,priority=100;
    constexpr auto targetMatch=static_cast<std::uint32_t>(parts::WeaponPartTargetFlagV1::MatchSourceKey);
    Point position(const Transform& t){return {t.translate[0],t.translate[1],t.translate[2]};}
}
Status SlideDriver::bind(const Profile& profile,const SlideBinding& binding,
    std::span<const parts::WeaponPartTargetV1> targets) noexcept {
    clear();
    if(cleanupPending_)return Status::Busy;
    const bool disabled=profile.grabPoints&&profile.grabPoints->empty();
    if(!api_.parts||!binding.generation||!binding.anchorKey||(!disabled&&targets.empty())||targets.size()>parts::kMaxTargets||
        profile.slideTrack>=binding.trackKeys.size()||
        profile.slideTracks.size()>parts::kMaxDrives)return Status::InvalidArgument;
    for(const auto index:profile.slideTracks)if(index>=binding.trackKeys.size()||!binding.trackKeys[index])return Status::TargetUnavailable;
    if(profile.grabPoints&&!disabled&&(!api_.grabLocations||!api_.grabLocations->setPinkyOperatingGrabPoints))return Status::UnsupportedMinor;
    if(profile.grabPoints&&profile.grabPoints->size()>parts::v1_3::kMaxGrabPoints)return Status::InvalidArgument;
    if(!disabled){
        const auto result=api_.parts->setWeaponPartTargetsV1(api_.owner,targets.data(),static_cast<std::uint32_t>(targets.size()));
        if(result!=Status::Ok)return result;
        targets_=true;
        if(profile.grabPoints){
            std::array<parts::v1_3::GrabPoint,parts::v1_3::kMaxGrabPoints> points{};
            for(std::size_t i=0;i<profile.grabPoints->size();++i){
                const auto& saved=(*profile.grabPoints)[i];auto& point=points[i];
                point.pointId=static_cast<unsigned>(i+1);point.weaponGenerationKey=binding.generation;
                point.sourceKey=binding.trackKeys[profile.slideTrack];point.groupId=group;
                point.handMask=saved.hands;point.radiusGame=saved.radius;std::copy(saved.position.begin(),saved.position.end(),point.pointInSource);
            }
            const auto status=api_.grabLocations->setPinkyOperatingGrabPoints(api_.owner,points.data(),static_cast<unsigned>(profile.grabPoints->size()));
            if(status!=Status::Ok){(void)clear();return status;}
        }
    }
    profile_=&profile;binding_=binding;return Status::Ok;
}
std::uint32_t SlideDriver::releaseControl() noexcept {
    const auto released=[](Status s){return s==Status::Ok||s==Status::OwnerNotRegistered||s==Status::OwnerRevoked;};
    if(visualHand_!=Hand::None&&api_.animation) {
        const auto status=api_.animation->clearHandVisualAuthorityV1(api_.owner,visualHand_);
        if(!released(status))return 0x50000u|static_cast<std::uint32_t>(status);
        visualHand_=Hand::None;
    }
    if(drive_){
        const auto status=api_.parts->clearWeaponPartDriveTargetsV1(api_.owner);
        if(!released(status))return 0x10000u|static_cast<std::uint32_t>(status);
        drive_=false;
    }
    if(control_){
        const auto status=api_.paper->clear(api_.paperOwner);
        if(status!=paper::api::PaperResultV1::Ok&&status!=paper::api::PaperResultV1::UnknownOwner)
            return 0x20000u|static_cast<std::uint32_t>(status);
        control_=false;
    }
    if(inputGate_){
        const auto status=api_.input->v1_3.clearReloadGesture(api_.owner);
        if(!released(status))return 0x30000u|static_cast<std::uint32_t>(status);
        inputGate_=false;
    }
    firstDriveFrame_=lastDriveFrame_=0;applied_=closing_=false;
    return 0;
}
SlideUpdate SlideDriver::clear() noexcept {
    auto result=SlideUpdate{motion_.active()?SlideEvent::Cancelled:SlideEvent::None,"lifecycle/configuration changed",0,motion_.progress(),motion_.peak()};
    if(gripSequence_){blockedSequence_=gripSequence_;blockedHand_=hand_;}
    auto status=releaseControl();
    if(targets_){
        const auto targetStatus=api_.parts->clearWeaponPartTargetsV1(api_.owner);
        if(targetStatus==Status::Ok||targetStatus==Status::OwnerNotRegistered||targetStatus==Status::OwnerRevoked)targets_=false;
        else if(!status)status=0x40000u|static_cast<std::uint32_t>(targetStatus);
    }
    profile_=nullptr;motion_.reset();hand_=Hand::None;gripSequence_=0;locked_=rackLatched_=rackPending_=fired_=ejectLatched_=ejectPending_=closedReported_=false;boltPull_=0;fireSeconds_=-1;
    if(!inputGate_)firing_=Hand::None;
    cleanupPending_=status!=0;clearTargetsPending_=cleanupPending_;
    if(status){result.event=SlideEvent::Failed;result.reason="cleanup incomplete; will retry on owner thread";result.status=status;}
    return result;
}
SlideUpdate SlideDriver::fail(const char* reason,std::uint32_t status) noexcept {
    auto result=SlideUpdate{SlideEvent::Failed,reason,status,motion_.progress(),motion_.peak()};
    if(gripSequence_){blockedSequence_=gripSequence_;blockedHand_=hand_;}
    const auto cleanup=releaseControl();motion_.reset();hand_=Hand::None;gripSequence_=0;locked_=rackLatched_=rackPending_=fired_=ejectLatched_=ejectPending_=closedReported_=false;boltPull_=0;fireSeconds_=-1;
    if(!inputGate_)firing_=Hand::None;
    cleanupPending_=cleanup!=0;clearTargetsPending_=false;
    if(cleanup){result.reason="cleanup incomplete after slide failure";result.status=cleanup;}
    return result;
}
bool SlideDriver::readHand(const core::SnapshotV1& frame,Hand hand,hands::HandFrameV1& out) const noexcept {
    return api_.hands->getHandFrameV1(api_.owner,hand,&out)==Status::Ok&&(out.flags&1)&&
        out.frameIndex==frame.frameIndex&&out.worldGeneration==frame.worldGeneration&&
        out.skeletonGeneration==frame.skeletonGeneration&&out.providerGeneration==frame.providerGeneration&&validTransform(out.transform);
}
SlideUpdate SlideDriver::update(const core::SnapshotV1& frame,const paper::api::PaperRuntimeStateV1& paperState) {
    if(cleanupPending_){
        if(clearTargetsPending_){const auto cleared=clear();if(cleared.event==SlideEvent::Failed)return {};}
        else {if(releaseControl()!=0)return {};cleanupPending_=false;firing_=Hand::None;}
        return {SlideEvent::Cancelled,"pending cleanup completed"};
    }
    if(!profile_)return {};
    const auto allowed=static_cast<std::uint32_t>(core::LifecycleFlag::PhysicsWriteAllowed)|static_cast<std::uint32_t>(core::LifecycleFlag::VisualWriteAllowed);
    if(!frame.providerReady||!frame.frikSkeletonReady||frame.menuBlocking||frame.configBlocking||(frame.lifecycleFlags&allowed)!=allowed)return clear();
    weapon::EquippedWeaponStateV1 equipped;
    const auto required=static_cast<std::uint32_t>(weapon::EquippedWeaponStateFlagV1::Valid)|static_cast<std::uint32_t>(weapon::EquippedWeaponStateFlagV1::WeaponDrawn);
    if(api_.weapon->getEquippedWeaponStateV1(api_.owner,&equipped)!=Status::Ok||equipped.weaponGenerationKey!=binding_.generation||
        equipped.weaponFormId!=binding_.weaponForm||(equipped.flags&required)!=required)return clear();
    if(paperState.weaponGenerationKey!=binding_.generation||paperState.weaponFormId!=binding_.weaponForm||
        paperState.worldGeneration!=frame.worldGeneration||paperState.skeletonGeneration!=frame.skeletonGeneration||
        paperState.rockProviderGeneration!=frame.providerGeneration||paperState.frameIndex>frame.frameIndex||frame.frameIndex-paperState.frameIndex>1)return clear();

    Hand firing{};if(api_.weapon->getPrimaryHandV1(api_.owner,&firing)!=Status::Ok||(firing!=Hand::Left&&firing!=Hand::Right))return clear();
    if((control_||inputGate_)&&firing!=firing_) {
        if(control_)return clear();
        const auto status=api_.input->v1_3.clearReloadGesture(api_.owner);
        if(status!=Status::Ok)return fail("firing-hand gate transfer failed",static_cast<unsigned>(status));
        inputGate_=false;
    }
    firing_=firing;
    parts::WeaponPartGripStateV1 grip;
    Hand holding=Hand::None;
    for(auto hand:{Hand::Left,Hand::Right}) {
        const auto mask=hand==Hand::Left?1u:2u;
        if(profile_->grabPoints&&std::none_of(profile_->grabPoints->begin(),profile_->grabPoints->end(),[&](const auto& p){return (p.hands&mask)!=0;}))continue;
        parts::WeaponPartGripStateV1 candidate;
        if(api_.parts->getWeaponPartGripStateV1(api_.owner,hand,&candidate)==Status::Ok&&candidate.active&&candidate.attachOnly&&candidate.gripSequence&&
            candidate.weaponGenerationKey==binding_.generation&&candidate.providerOwnerToken==api_.owner&&candidate.providerGroupId==group&&(profile_->mechanism==Mechanism::Pistol?hand!=firing:
                profile_->grabPoints.has_value()||std::any_of(profile_->operatingHands.begin(),profile_->operatingHands.end(),[&](const auto& fit){return fit.hand==hand;}))){
            holding=hand;grip=candidate;break;
        }
    }
    if(holding==blockedHand_&&grip.gripSequence==blockedSequence_)holding=Hand::None;
    SlideUpdate event;
    if(motion_.held()&&(holding!=hand_||grip.gripSequence!=gripSequence_)) {
        motion_.release();event={SlideEvent::Released,profile_->springReturn?"spring return":"manual bolt holds position",0,motion_.progress(),motion_.peak()};
    }
    const bool persistent=profile_->mechanism!=Mechanism::Pistol;
    if(visualHand_!=Hand::None&&(!motion_.held()||visualHand_!=holding)&&api_.animation) {
        const auto status=api_.animation->clearHandVisualAuthorityV1(api_.owner,visualHand_);
        if(status!=Status::Ok)return fail("operating hand pose release failed",static_cast<unsigned>(status));visualHand_=Hand::None;
    }
    if(!persistent&&holding==Hand::None&&!motion_.active()&&!drive_)return event;

    parts::SourcePoseV1 anchor;
    const auto anchorStatus=api_.parts->querySourcePose(api_.owner,binding_.generation,binding_.anchorKey,&anchor);
    if(anchorStatus!=Status::Ok||!validTransform(anchor.world)||!validTransform(anchor.weaponRootLocal))return fail("weapon coordinate frame unavailable",static_cast<std::uint32_t>(anchorStatus));

    if(holding!=Hand::None&&!motion_.held()) {
        hands::HandFrameV1 hand;
        if(!readHand(frame,holding,hand))return fail("tracked hand unavailable");
        hand_=holding;gripSequence_=grip.gripSequence;firing_=firing;closing_=false;
        motion_.begin(*profile_,transformPoint(inverse(anchor.world),position(hand.transform)));
        if(locked_&&mechanism()!=Mechanism::ChargingHandle)rackLatched_=true;
        event={SlideEvent::Grabbed,"using full exported follower curves",0,motion_.progress(),motion_.peak()};
    }
    if(!std::isfinite(frame.deltaSeconds)||frame.deltaSeconds<0)return fail("invalid frame timing");
    if(motion_.held()) {
        hands::HandFrameV1 hand;
        if(!readHand(frame,hand_,hand))return fail("tracked hand lost while pulling");
        motion_.pull(transformPoint(inverse(anchor.world),position(hand.transform)));
        if(locked_&&manualUnlock_&&(motion_.overpulled()||(mechanism()==Mechanism::ChargingHandle&&motion_.progress()>=.95f)))locked_=false;
        if(locked_&&mechanism()!=Mechanism::ChargingHandle)motion_.holdOpen();
    }else if(locked_&&mechanism()!=Mechanism::ChargingHandle)motion_.holdOpen();
    else if(mechanism()!=Mechanism::ManualBolt)motion_.tick(frame.deltaSeconds);
    if(mechanism()==Mechanism::ManualBolt)motion_.tick(frame.deltaSeconds);
    if(motion_.held()||mechanism()==Mechanism::ManualBolt) {
        if(!ejectLatched_&&motion_.progress()>=profile_->ejectProgress){ejectPending_=true;ejectLatched_=true;}
        const float rear=mechanism()==Mechanism::ManualBolt?.999f:(mechanism()==Mechanism::Pistol?.98f:.95f);
        if(!rackLatched_&&motion_.progress()>=rear){rackPending_=true;rackLatched_=true;}
        if(motion_.progress()<.001f){rackLatched_=false;ejectLatched_=false;}
        else if(mechanism()!=Mechanism::ManualBolt&&motion_.progress()<.5f)rackLatched_=false;
    }

    if(mechanism()==Mechanism::ChargingHandle) {
        if(locked_)boltPull_=1;
        else if(motion_.held())boltPull_=motion_.progress();
        else boltPull_=std::max(motion_.progress(),boltPull_-frame.deltaSeconds*4.f);
    }else boltPull_=0;
    if(fireSeconds_>=0) {
        fireSeconds_+=frame.deltaSeconds;
        const float limit=locked_?profile_->fireDuration*float(profile_->fireOpen)/float(profile_->fireCycle.size()-1):profile_->fireDuration;
        if(fireSeconds_>=limit)fireSeconds_=-1;
    }
    if(motion_.progress()>0||boltPull_>0||locked_)closedReported_=false;

    // The slide-only path leases PAPER for its gesture. A full reload session
    // owns that lease externally and keeps it after the slide returns.
    if(!api_.externalControl) {
        paper::physical_reload::v2::Request request;
        if(mechanism()==Mechanism::ManualBolt)request.flags=static_cast<std::uint32_t>(paper::physical_reload::v2::Flag::ManualCycle);
        request.weaponFormId=binding_.weaponForm;request.weaponGenerationKey=binding_.generation;
        request.observedFrame=paperState.frameIndex;request.worldGeneration=frame.worldGeneration;
        request.skeletonGeneration=frame.skeletonGeneration;request.rockProviderGeneration=frame.providerGeneration;
        request.paperProviderGeneration=paperState.paperProviderGeneration;
        const auto paperResult=api_.paper->acquire(api_.paperOwner,&request);
        if(paperResult!=paper::api::PaperResultV1::Ok)return fail("PAPER declined slide control",static_cast<std::uint32_t>(paperResult));
        control_=true;
    }
    if(!api_.externalControl) {
        input::v1_3::ReloadGestureRequest request;
        request.hand=firing_;request.weaponFormId=binding_.weaponForm;request.weaponGenerationKey=binding_.generation;
        request.flags=(!persistent||motion_.active()||locked_||boltPull_>0)?1u:0u;
        if(api_.input->v1_3.v1_2.v1_1.v1.getSample(api_.owner,&request.sample)!=Status::Ok)return fail("slide trigger gate sample unavailable");
        const auto status=api_.input->setGameplayReloadGesture(api_.owner,&request);
        if(status!=Status::Ok)return fail("slide trigger gate declined",static_cast<unsigned>(status));
        inputGate_=true;
    }

    if(drive_&&frame.frameIndex>lastDriveFrame_) {
        std::array<parts::WeaponPartDriveApplicationResultV1,parts::kMaxDrives> results;
        std::uint32_t count{},matches{};
        const auto result=api_.parts->copyWeaponPartDriveApplicationResultsV1(api_.owner,results.data(),static_cast<std::uint32_t>(results.size()),&count);
        if(result!=Status::Ok||count>results.size())return fail("drive result unavailable",static_cast<std::uint32_t>(result));
        for(std::uint32_t i=0;i<count;++i)if(results[i].ownerToken==api_.owner&&results[i].groupId==group&&results[i].weaponGenerationKey==binding_.generation&&results[i].frameIndex>=lastDriveFrame_) {
            if(results[i].result!=parts::WeaponPartDriveApplicationV1::Applied)return fail("part drive rejected",static_cast<std::uint32_t>(results[i].result));
            ++matches;
        }
        if(matches==profile_->slideTracks.size()) {
            if(closing_&&!closedReported_&&motion_.progress()==0&&boltPull_==0&&!locked_&&fireSeconds_<0) {
                closedReported_=true;
                if(persistent)event={SlideEvent::Returned,"operating group reached closed pose",0,0,motion_.peak()};
                else {
                const auto peak=motion_.peak();const auto cleanup=releaseControl();if(cleanup)return fail("closed-pose cleanup incomplete",cleanup);
                motion_.reset();rackLatched_=false;gripSequence_=0;hand_=firing_=Hand::None;
                return {SlideEvent::Returned,"all followers reached closed pose",0,0,peak};
                }
            }
            if(!applied_&&event.event==SlideEvent::None)event={SlideEvent::DrivesApplied,"all followers applied",0,motion_.progress(),motion_.peak()};
            applied_=true;
        }else if(frame.frameIndex>firstDriveFrame_+2)return fail("part drives have no complete application result");
    }
    std::array<parts::WeaponPartDriveTargetV1,parts::kMaxDrives> drives;
    std::uint32_t count=0;
    for(auto track:profile_->slideTracks) {
        auto& drive=drives[count++];drive.flags=targetMatch;drive.driveSpace=parts::WeaponPartDriveSpaceV1::WeaponRootLocal;
        drive.weaponGenerationKey=binding_.generation;drive.sourceKey=binding_.trackKeys[track];drive.groupId=group;drive.priority=priority;drive.leaseFrames=2;
        const float pull=mechanism()==Mechanism::ChargingHandle&&(track==profile_->boltTrack||profile_->tracks[track].boltFollower)?boltPull_:motion_.progress();
        const auto& source=profile_->tracks[track];
        const auto pose=source.payload&&!payloadFeeding_?(payloadLoaded_?source.loadedRest:source.emptyRest):
            sampleMechanism(*profile_,track,pull,motion_.closingPath(),fired_,source.payload?-1.f:fireSeconds_);
        drive.targetTransform=compose(anchor.weaponRootLocal,transform(pose));
        std::memcpy(drive.sourceName,profile_->tracks[track].name.c_str(),profile_->tracks[track].name.size()+1);
    }
    const auto submitted=api_.parts->setWeaponPartDriveTargetsV1(api_.owner,drives.data(),count);
    if(submitted!=Status::Ok)return fail("part drive submission failed",static_cast<std::uint32_t>(submitted));
    if(!drive_)firstDriveFrame_=frame.frameIndex;
    drive_=true;lastDriveFrame_=frame.frameIndex;
    closing_=motion_.progress()==0&&boltPull_==0&&!locked_&&fireSeconds_<0&&(!motion_.held()||mechanism()==Mechanism::ManualBolt);
    if(motion_.held()&&api_.animation) {
        const auto fit=std::find_if(profile_->operatingHands.begin(),profile_->operatingHands.end(),[&](const auto& value){return value.hand==hand_;});
        if(fit!=profile_->operatingHands.end()) {
            animation::HandVisualAuthorityRequestV1 pose;pose.hand=hand_;pose.flags=3;pose.priority=100;pose.leaseFrames=2;
            pose.worldGeneration=frame.worldGeneration;pose.skeletonGeneration=frame.skeletonGeneration;pose.providerGeneration=frame.providerGeneration;
            pose.worldTransform=compose(compose(anchor.world,transform(sampleMechanism(*profile_,profile_->slideTrack,motion_.progress(),motion_.closingPath(),fired_))),fit->placement);
            pose.fingerLocalTransformMask=32767;std::copy(fit->fingers.begin(),fit->fingers.end(),pose.fingerLocalTransforms);
            const auto status=api_.animation->setHandVisualAuthorityV1(api_.owner,&pose);
            if(status!=Status::Ok)return fail("saved operating-hand pose rejected",static_cast<unsigned>(status));visualHand_=hand_;
        }
    }
    return event;
}
}
