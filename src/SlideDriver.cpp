#include "AuthoredGripPriority.h"
#include "RockAccess.h"
#include "SlideDriver.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace diamond {
using namespace rock::api;
namespace parts=rock::api::weaponparts;
namespace {
    constexpr std::uint32_t group=1,priority=100;
    constexpr auto targetMatch=static_cast<std::uint32_t>(parts::TargetFlag::MatchSourceKey);
    Point position(const Transform& t){return {t.translate[0],t.translate[1],t.translate[2]};}
    // Palm distance beyond a grab point's radius, in game units: the handle
    // starts to deploy at the first and is fully out at the second, which is
    // farther than a fingertip reaches from the palm.
    constexpr float deployStart=14,deployFull=8;
}
Status SlideDriver::bind(const Profile& profile,const SlideBinding& binding,
    std::span<const parts::Target> targets) noexcept {
    clear();
    presentationDriveCount_=0;
    if(cleanupPending_)return Status::Busy;
    // A manual cell has no operating group. Keep the generation/frame binding
    // for the magazine driver without publishing a fictitious grab target.
    if(profile.mechanism==Mechanism::ManualCell){
        if(!binding.generation||!binding.anchorKey)return Status::InvalidArgument;
        profile_=&profile;binding_=binding;return Status::Ok;
    }
    const bool disabled=profile.grabPoints&&profile.grabPoints->empty();
    if(!api_.parts||!binding.generation||!binding.anchorKey||(!disabled&&targets.empty())||targets.size()>parts::kMaxTargets||
        profile.slideTrack>=binding.trackKeys.size()||
        profile.slideTracks.size()>parts::kMaxDrives)return Status::InvalidArgument;
    for(const auto index:profile.slideTracks)if(index>=binding.trackKeys.size()||!binding.trackKeys[index])return Status::TargetUnavailable;
    if(profile.grabPoints&&!disabled&&(!api_.parts||!api_.parts->setGrabPoints))return Status::UnsupportedMinor;
    if(profile.grabPoints&&profile.grabPoints->size()>parts::kMaxGrabPoints)return Status::InvalidArgument;
    if((profile.operatingFingers[0].hand!=Hand::None||profile.operatingFingers[1].hand!=Hand::None)&&(!api_.animation||!api_.animation->setHandVisualAuthority||!api_.animation->clearHandVisualAuthority))return Status::UnsupportedMinor;
    if(!disabled){
        const auto result=api_.parts->setPartTargets(api_.owner,kReloadWeaponSlot,targets.data(),static_cast<std::uint32_t>(targets.size()));
        if(result!=Status::Ok)return result;
        targets_=true;
        if(profile.grabPoints){
            std::array<parts::GrabPoint,parts::kMaxGrabPoints> points{};
            for(std::size_t i=0;i<profile.grabPoints->size();++i){
                const auto& saved=(*profile.grabPoints)[i];auto& point=points[i];
                point.pointId=static_cast<unsigned>(i+1);point.weaponGenerationKey=binding.generation;
                point.sourceKey=binding.trackKeys[profile.slideTrack];point.groupId=group;
                point.handMask=saved.hands;point.radiusGame=saved.radius;point.pointInSource={saved.position[0],saved.position[1],saved.position[2]};
            }
            const auto status=api_.parts->setGrabPoints(api_.owner,kReloadWeaponSlot,points.data(),static_cast<unsigned>(profile.grabPoints->size()));
            if(status!=Status::Ok){(void)clear();return status;}
        }
    }
    profile_=&profile;binding_=binding;return Status::Ok;
}
std::uint32_t SlideDriver::clearFingers() noexcept {
    if(fingerHand_==Hand::None)return 0;
    const auto result=api_.animation->clearHandVisualAuthority(api_.owner,fingerHand_);
    if(result!=Status::Ok&&result!=Status::OwnerNotRegistered&&result!=Status::OwnerRevoked)return 0x50000u|static_cast<std::uint32_t>(result);
    fingerHand_=Hand::None;return 0;
}
std::uint32_t SlideDriver::releaseControl() noexcept {
    if(const auto status=clearFingers())return status;
    const auto released=[](Status s){return s==Status::Ok||s==Status::OwnerNotRegistered||s==Status::OwnerRevoked;};
    if(drive_){
        const auto status=api_.parts->clearDriveTargets(api_.owner,kReloadWeaponSlot);
        if(!released(status))return 0x10000u|static_cast<std::uint32_t>(status);
        drive_=false;
    }
    if(control_){
        const auto status=api_.paper->clear(api_.paperOwner);
        if(status!=paper::api::Status::Ok&&status!=paper::api::Status::UnknownOwner)
            return 0x20000u|static_cast<std::uint32_t>(status);
        control_=false;
    }
    if(inputGate_){
        const auto status=api_.input->clearReloadGesture(api_.owner);
        if(!released(status))return 0x30000u|static_cast<std::uint32_t>(status);
        inputGate_=false;
    }
    firstDriveFrame_=lastDriveFrame_=0;applied_=closing_=false;
    return 0;
}
SlideUpdate SlideDriver::clear() noexcept {
    notched_=notchAllowed_=notchReleasedGrip_=false;slapFrames_={};
    auto result=SlideUpdate{motion_.active()?SlideEvent::Cancelled:SlideEvent::None,"lifecycle/configuration changed",0,motion_.progress(),motion_.peak()};
    if(gripSequence_){blockedSequence_=gripSequence_;blockedHand_=hand_;}
    auto status=releaseControl();
    if(targets_){
        const auto targetStatus=api_.parts->clearPartTargets(api_.owner,kReloadWeaponSlot);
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
    notched_=notchAllowed_=notchReleasedGrip_=false;slapFrames_={};
    auto result=SlideUpdate{SlideEvent::Failed,reason,status,motion_.progress(),motion_.peak()};
    if(gripSequence_){blockedSequence_=gripSequence_;blockedHand_=hand_;}
    const auto cleanup=releaseControl();motion_.reset();hand_=Hand::None;gripSequence_=0;locked_=rackLatched_=rackPending_=fired_=ejectLatched_=ejectPending_=closedReported_=false;boltPull_=0;fireSeconds_=-1;
    if(!inputGate_)firing_=Hand::None;
    cleanupPending_=cleanup!=0;clearTargetsPending_=false;
    if(cleanup){result.reason="cleanup incomplete after slide failure";result.status=cleanup;}
    return result;
}
bool SlideDriver::readHand(const core::Snapshot& frame,Hand hand,hands::HandFrame& out) const noexcept {
    return api_.hands->getHandFrame(api_.owner,hand,&out)==Status::Ok&&(out.flags&1)&&
        out.sample.frameIndex==frame.sample.frameIndex&&out.sample.worldGeneration==frame.sample.worldGeneration&&
        out.sample.skeletonGeneration==frame.sample.skeletonGeneration&&out.sample.providerGeneration==frame.sample.providerGeneration&&validTransform(out.transform);
}
bool SlideDriver::slapContact(const core::Snapshot& frame,Hand hand,const Transform* palm) noexcept {
    if(hand!=Hand::Left&&hand!=Hand::Right)return false;
    const auto slot=hand==Hand::Left?1u:0u;
    if(!acceptsSlap()||!(notched_||(profile_->slapClose&&motion_.progress()>.001f))||motion_.held()||!palm||!validTransform(*palm)||!profile_->grabPoints||
        !std::isfinite(frame.deltaSeconds)||frame.deltaSeconds<=0||frame.deltaSeconds>.1f){slapFrames_[slot]=0;return false;}
    parts::SourcePose source;
    if(api_.parts->querySourcePose(api_.owner,kReloadWeaponSlot,binding_.generation,binding_.trackKeys[profile_->slideTrack],&source)!=Status::Ok||!validTransform(source.world)){slapFrames_[slot]=0;return false;}
    const Point current=transformPoint(inverse(source.world),position(*palm)),previous=slapPrevious_[slot];
    const bool consecutive=slapFrames_[slot]&&frame.sample.frameIndex==slapFrames_[slot]+1;
    slapFrames_[slot]=frame.sample.frameIndex;slapPrevious_[slot]=current;
    if(!consecutive)return false;
    Point delta{};float length2=0;for(int i=0;i<3;++i){delta[i]=current[i]-previous[i];length2+=delta[i]*delta[i];}
    // Swept palm contact avoids tunnelling. A stationary hover or a newly
    // acquired/teleported sample cannot release a latched handle.
    if(length2<625.f*frame.deltaSeconds*frame.deltaSeconds||length2>400)return false;
    const auto mask=hand==Hand::Left?1u:2u;
    for(const auto& point:*profile_->grabPoints) {
        if(!(point.hands&mask))continue;
        float start2=0,projection=0;for(int i=0;i<3;++i){const float d=point.position[i]-previous[i];start2+=d*d;projection+=d*delta[i];}
        const float radius=point.radius;
        if(start2<=radius*radius)continue;
        const float u=std::clamp(projection/length2,0.f,1.f);float distance2=0;
        for(int i=0;i<3;++i){const float d=previous[i]+u*delta[i]-point.position[i];distance2+=d*d;}
        if(distance2<=radius*radius){releaseLock();motion_.close();return true;}
    }
    return false;
}
SlideUpdate SlideDriver::update(const core::Snapshot& frame,const Transform* leftPalm,const Transform* rightPalm) {
    if(cleanupPending_){
        if(clearTargetsPending_){const auto cleared=clear();if(cleared.event==SlideEvent::Failed)return {};}
        else {if(releaseControl()!=0)return {};cleanupPending_=false;firing_=Hand::None;}
        return {SlideEvent::Cancelled,"pending cleanup completed"};
    }
    if(!profile_)return {};
    const auto allowed=static_cast<std::uint32_t>(core::LifecycleFlag::PhysicsWriteAllowed)|static_cast<std::uint32_t>(core::LifecycleFlag::VisualWriteAllowed);
    if(!frame.providerReady||!frame.frikSkeletonReady||frame.menuBlocking||frame.configBlocking||(frame.lifecycleFlags&allowed)!=allowed)return clear();
    weapon::WeaponState equipped;
    const auto required=static_cast<std::uint32_t>(weapon::WeaponStateFlag::Valid)|static_cast<std::uint32_t>(weapon::WeaponStateFlag::WeaponDrawn);
    if(api_.weapon->getWeaponState(api_.owner,kReloadWeaponSlot,&equipped)!=Status::Ok||equipped.weaponGenerationKey!=binding_.generation||
        equipped.weaponFormId!=binding_.weaponForm||(equipped.flags&required)!=required)return clear();
    if(profile_->mechanism==Mechanism::ManualCell)return {};
    const Hand firing=firingHand(*api_.weapon,api_.owner);if(firing!=Hand::Left&&firing!=Hand::Right)return clear();
    if((control_||inputGate_)&&firing!=firing_) {
        if(control_)return clear();
        const auto status=api_.input->clearReloadGesture(api_.owner);
        if(status!=Status::Ok)return fail("firing-hand gate transfer failed",static_cast<unsigned>(status));
        inputGate_=false;
    }
    firing_=firing;
    parts::GripState grip;
    Hand holding=Hand::None;
    for(auto hand:{Hand::Left,Hand::Right}) {
        const auto mask=hand==Hand::Left?1u:2u;
        if(profile_->grabPoints&&std::none_of(profile_->grabPoints->begin(),profile_->grabPoints->end(),[&](const auto& p){return (p.hands&mask)!=0;}))continue;
        parts::GripState candidate;
        if(api_.parts->getGripState(api_.owner,hand,&candidate)==Status::Ok&&candidate.active&&candidate.attachOnly&&candidate.gripSequence&&
            candidate.weaponGenerationKey==binding_.generation&&candidate.targetOwner==api_.owner&&candidate.targetGroupId==group){
            holding=hand;grip=candidate;break;
        }
    }
    if(holding==blockedHand_&&grip.gripSequence==blockedSequence_)holding=Hand::None;
    SlideUpdate event;
    if(motion_.held()&&(holding!=hand_||grip.gripSequence!=gripSequence_)) {
        if(const auto status=clearFingers())return fail("operating finger release failed",status);
        motion_.release();event={SlideEvent::Released,profile_->springReturn?"spring return":"manual bolt holds position",0,motion_.progress(),motion_.peak()};
    }
    const bool persistent=profile_->mechanism!=Mechanism::Pistol;
    if(!persistent&&holding==Hand::None&&!motion_.active()&&!drive_)return event;

    parts::SourcePose anchor;
    const auto anchorStatus=api_.parts->querySourcePose(api_.owner,kReloadWeaponSlot,binding_.generation,binding_.anchorKey,&anchor);
    if(anchorStatus!=Status::Ok||!validTransform(anchor.world)||!validTransform(anchor.weaponRootLocal))return fail("weapon coordinate frame unavailable",static_cast<std::uint32_t>(anchorStatus));

    if(holding!=Hand::None&&!motion_.held()) {
        hands::HandFrame hand;
        if(!readHand(frame,holding,hand))return fail("tracked hand unavailable");
        notchReleasedGrip_=false;hand_=holding;gripSequence_=grip.gripSequence;firing_=firing;closing_=false;
        if(!motion_.begin(*profile_,transformPoint(inverse(anchor.world),position(hand.transform))))
            return fail("operating controller stroke is degenerate");
        if(locked_&&mechanism()!=Mechanism::ChargingHandle)rackLatched_=true;
        const bool authored=std::any_of(profile_->operatingFingers.begin(),profile_->operatingFingers.end(),[&](const auto& pose){return pose.hand==hand_;});
        event={SlideEvent::Grabbed,authored?"full follower motion; authored operating fingers":"full follower motion; no authored fingers for this hand",0,motion_.progress(),motion_.peak()};
    }
    if(!std::isfinite(frame.deltaSeconds)||frame.deltaSeconds<0)return fail("invalid frame timing");
    if(motion_.held()) {
        hands::HandFrame hand;
        if(!readHand(frame,hand_,hand))return fail("tracked hand lost while pulling");
        motion_.pull(transformPoint(inverse(anchor.world),position(hand.transform)));
        if(notched_&&manualUnlock_&&motion_.displaced()){releaseLock();notchReleasedGrip_=true;}
        if(locked_&&!openBolt()&&!notched_&&manualUnlock_&&(motion_.overpulled()||(mechanism()==Mechanism::ChargingHandle&&motion_.progress()>=.95f)))locked_=false;
        if(locked_&&mechanism()!=Mechanism::ChargingHandle)motion_.holdOpen();
    }else if(notched_||(locked_&&mechanism()!=Mechanism::ChargingHandle))motion_.holdOpen();
    else if(mechanism()!=Mechanism::ManualBolt)motion_.tick(frame.deltaSeconds);
    if(mechanism()==Mechanism::ManualBolt)motion_.tick(frame.deltaSeconds);
    if(openBolt()&&motion_.held()&&motion_.progress()>=.98f)lockOpen();
    if(usesSlap()&&notchAllowed_&&!notchReleasedGrip_&&motion_.held()&&motion_.progress()>=.98f)latchNotch();
    if(notched_)motion_.holdOpen();
    if(motion_.held()||mechanism()==Mechanism::ManualBolt) {
        if(!ejectLatched_&&motion_.progress()>=profile_->ejectProgress){ejectPending_=true;ejectLatched_=true;}
        const float rear=mechanism()==Mechanism::ManualBolt?.999f:(mechanism()==Mechanism::Pistol?.98f:.95f);
        if(!rackLatched_&&motion_.progress()>=rear){rackPending_=true;rackLatched_=true;}
        if(motion_.progress()<.001f){rackLatched_=false;ejectLatched_=false;}
        else if(mechanism()!=Mechanism::ManualBolt&&motion_.progress()<.5f)rackLatched_=false;
    }

    if(mechanism()==Mechanism::ChargingHandle) {
        if(locked_||(openBolt()&&fireSeconds_>=0))boltPull_=1;
        else if(motion_.held())boltPull_=motion_.progress();
        else boltPull_=std::max(motion_.progress(),boltPull_-frame.deltaSeconds*4.f);
    }else boltPull_=0;
    if(fireSeconds_>=0) {
        fireSeconds_+=frame.deltaSeconds;
        const float limit=locked_&&!openBolt()?profile_->fireDuration*float(profile_->fireOpen)/float(profile_->fireCycle.size()-1):profile_->fireDuration;
        if(fireSeconds_>=limit)fireSeconds_=-1;
    }

    // The slide-only path leases PAPER for its gesture. A full reload session
    // owns that lease externally and keeps it after the slide returns.
    if(!api_.externalControl) {
        paper::api::physical_reload::Request request;
        if(mechanism()==Mechanism::ManualBolt)request.flags=static_cast<std::uint32_t>(paper::api::physical_reload::Flag::ManualCycle);
        request.weaponFormId=binding_.weaponForm;request.weaponGenerationKey=binding_.generation;
        request.observedFrame=frame.sample.frameIndex;request.worldGeneration=frame.sample.worldGeneration;
        request.skeletonGeneration=frame.sample.skeletonGeneration;request.rockProviderGeneration=frame.sample.providerGeneration;

        const auto paperResult=api_.paper->acquire(api_.paperOwner,&request);
        if(paperResult!=paper::api::Status::Ok)return fail("PAPER declined slide control",static_cast<std::uint32_t>(paperResult));
        control_=true;
    }
    if(!api_.externalControl) {
        input::ReloadGestureRequest request;
        request.weaponSlot=kReloadWeaponSlot;request.hand=firing_;request.weaponFormId=binding_.weaponForm;request.weaponGenerationKey=binding_.generation;
        request.flags=reloadGestureFlags(!persistent||motion_.active()||locked_||boltPull_>0);
        if(api_.input->getSample(api_.owner,&request.sample)!=Status::Ok)return fail("slide trigger gate sample unavailable");
        const auto status=api_.input->setReloadGesture(api_.owner,&request);
        if(status!=Status::Ok)return fail("slide trigger gate declined",static_cast<unsigned>(status));
        inputGate_=true;
    }

    if(drive_&&frame.sample.frameIndex>lastDriveFrame_) {
        std::array<parts::DriveResult,parts::kMaxDrives> results;
        std::uint32_t count{},matches{};
        const auto result=api_.parts->copyDriveResults(api_.owner,kReloadWeaponSlot,results.data(),static_cast<std::uint32_t>(results.size()),&count);
        if(result!=Status::Ok||count>results.size())return fail("drive result unavailable",static_cast<std::uint32_t>(result));
        for(std::uint32_t i=0;i<count;++i)if(results[i].owner==api_.owner&&results[i].groupId==group&&results[i].weaponGenerationKey==binding_.generation&&results[i].frameIndex>=lastDriveFrame_) {
            if(results[i].result!=parts::DriveApplication::Applied)return fail("part drive rejected",static_cast<std::uint32_t>(results[i].result));
            ++matches;
        }
        if(matches==profile_->slideTracks.size()) {
            // closing_ describes the submitted pose being acknowledged, not
            // this frame's controller position. A new rearward movement must
            // not erase the completed close from the preceding frame.
            if(closing_&&!closedReported_) {
                closedReported_=true;
                if(persistent||motion_.held())event={SlideEvent::Returned,"operating group reached closed pose",0,0,motion_.peak()};
                else {
                const auto peak=motion_.peak();const auto cleanup=releaseControl();if(cleanup)return fail("closed-pose cleanup incomplete",cleanup);
                motion_.reset();rackLatched_=false;gripSequence_=0;hand_=firing_=Hand::None;
                return {SlideEvent::Returned,"all followers reached closed pose",0,0,peak};
                }
            }
            if(!applied_&&event.event==SlideEvent::None)event={SlideEvent::DrivesApplied,"all followers applied",0,motion_.progress(),motion_.peak()};
            applied_=true;
        }else if(frame.sample.frameIndex>firstDriveFrame_+2)return fail("part drives have no complete application result");
    }
    if(motion_.progress()>0||boltPull_>0||locked_)closedReported_=false;
    const auto pullOf=[&](std::uint32_t track){
        return mechanism()==Mechanism::ChargingHandle&&!(profile_->singleHandle&&track==profile_->slideTrack)&&(track==profile_->boltTrack||profile_->tracks[track].boltFollower)?boltPull_:motion_.progress();
    };
    // A folding handle is presented deployed to a hand that is about to take
    // it, so the grab lands on the extended tab instead of unfolding it under
    // the fingers. The palm is measured against the grab point both stowed and
    // deployed and the nearer one counts, so deploying never moves the point
    // out of the hand's range; the distance alone sets the weight.
    float deploy=motion_.held()?1.f:0.f;
    if(const auto handle=profile_->slideTrack;!motion_.held()&&profile_->grabPoints&&!profile_->tracks[handle].grabPoses.empty()) {
        const std::array reach{transform(sampleMechanism(*profile_,handle,pullOf(handle),motion_.closingPath(),fired_)),transform(sampleGrabPose(*profile_,handle,pullOf(handle)))};
        const auto weaponFromWorld=inverse(anchor.world);
        for(const auto hand:{Hand::Left,Hand::Right}) {
            const auto* palm=hand==Hand::Left?leftPalm:rightPalm;
            grab::HandInteractionState state;
            if(hand==firing_||!palm||!validTransform(*palm)||!api_.grab||api_.grab->getHandInteractionState(api_.owner,hand,&state)!=Status::Ok||!handoffAvailable(state,frame,hand))continue;
            const auto at=transformPoint(weaponFromWorld,position(*palm));
            for(const auto& point:*profile_->grabPoints)if(point.hands&(hand==Hand::Left?1u:2u))for(const auto& pose:reach) {
                const auto target=transformPoint(pose,point.position);
                const float beyond=std::sqrt((at[0]-target[0])*(at[0]-target[0])+(at[1]-target[1])*(at[1]-target[1])+(at[2]-target[2])*(at[2]-target[2]))-point.radius;
                deploy=std::max(deploy,std::clamp((deployStart-beyond)/(deployStart-deployFull),0.f,1.f));
            }
        }
    }
    std::array<parts::DriveTarget,parts::kMaxDrives> drives;
    std::uint32_t count=0;
    for(auto track:profile_->slideTracks) {
        auto& drive=drives[count++];drive.flags=targetMatch;drive.driveSpace=parts::DriveSpace::WeaponRootLocal;
        drive.weaponGenerationKey=binding_.generation;drive.sourceKey=binding_.trackKeys[track];drive.groupId=group;drive.priority=priority;drive.leaseFrames=2;
        const float pull=pullOf(track);
        const auto& source=profile_->tracks[track];
        const bool rests=source.payload&&!payloadFeeding_;
        Transform local;
        if(motion_.held()&&!source.grabPoses.empty())local=transform(sampleGrabPose(*profile_,track,pull));
        else if(rests)local=transform(payloadLoaded_?source.loadedRest:source.emptyRest);
        else if(deploy>0&&!source.grabPoses.empty()) {
            const auto stowed=sampleMechanism(*profile_,track,pull,motion_.closingPath(),fired_);
            local=transform(swing(stowed,sampleGrabPose(*profile_,track,pull),deploy));
            // A shot still moves a deployed handle that rides the bolt: its
            // firing motion, taken relative to the stowed pose, carries over.
            if(fireSeconds_>=0&&!source.payload)local=compose(compose(transform(sampleMechanism(*profile_,track,pull,motion_.closingPath(),fired_,fireSeconds_)),inverse(transform(stowed))),local);
        }else local=transform(sampleMechanism(*profile_,track,pull,motion_.closingPath(),fired_,source.payload?-1.f:fireSeconds_));
        drive.targetTransform=compose(anchor.weaponRootLocal,local);
        std::memcpy(drive.sourceName,profile_->tracks[track].name.c_str(),profile_->tracks[track].name.size()+1);
    }
    const auto submitted=api_.parts->setDriveTargets(api_.owner,kReloadWeaponSlot,drives.data(),count);
    if(submitted!=Status::Ok)return fail("part drive submission failed",static_cast<std::uint32_t>(submitted));
    std::copy_n(drives.begin(),count,presentationDrives_.begin());presentationDriveCount_=count;
    if(!drive_)firstDriveFrame_=frame.sample.frameIndex;
    drive_=true;lastDriveFrame_=frame.sample.frameIndex;
    closing_=motion_.progress()==0&&boltPull_==0&&!locked_&&fireSeconds_<0;
    if(motion_.held())for(const auto& saved:profile_->operatingFingers)if(saved.hand==hand_) {
        animation::HandVisualAuthorityRequest pose;
        pose.hand=hand_;pose.flags=static_cast<std::uint32_t>(animation::HandVisualAuthorityFlag::FingerLocalTransforms);
        pose.priority=kAuthoredGripPriority;pose.fingerLocalTransformMask=0x7fff;pose.leaseFrames=2;
        pose.worldGeneration=frame.sample.worldGeneration;pose.skeletonGeneration=frame.sample.skeletonGeneration;pose.providerGeneration=frame.sample.providerGeneration;
        std::copy(saved.joints.begin(),saved.joints.end(),pose.fingerLocalTransforms);
        const auto status=api_.animation->setHandVisualAuthority(api_.owner,&pose);
        if(status!=Status::Ok)return fail("operating finger pose declined",static_cast<unsigned>(status));
        fingerHand_=hand_;break;
    }
    return event;
}
}
