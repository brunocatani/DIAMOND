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
    if(!api_.parts||!binding.generation||!binding.anchorKey||targets.empty()||targets.size()>parts::kMaxTargets||
        !profile.springReturn||profile.slideTracks.size()>parts::kMaxDrives)return Status::InvalidArgument;
    for(const auto index:profile.slideTracks)if(!binding.trackKeys[index])return Status::TargetUnavailable;
    const auto result=api_.parts->setWeaponPartTargetsV1(api_.owner,targets.data(),static_cast<std::uint32_t>(targets.size()));
    if(result!=Status::Ok)return result;
    profile_=&profile;binding_=binding;targets_=true;return Status::Ok;
}
std::uint32_t SlideDriver::releaseControl() noexcept {
    const auto released=[](Status s){return s==Status::Ok||s==Status::OwnerNotRegistered||s==Status::OwnerRevoked;};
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
        const auto status=api_.input->clearHandInputSuppressionV1(api_.owner,firing_);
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
    profile_=nullptr;motion_.reset();hand_=Hand::None;gripSequence_=0;locked_=rackLatched_=rackPending_=false;
    if(!inputGate_)firing_=Hand::None;
    cleanupPending_=status!=0;clearTargetsPending_=cleanupPending_;
    if(status){result.event=SlideEvent::Failed;result.reason="cleanup incomplete; will retry on owner thread";result.status=status;}
    return result;
}
SlideUpdate SlideDriver::fail(const char* reason,std::uint32_t status) noexcept {
    auto result=SlideUpdate{SlideEvent::Failed,reason,status,motion_.progress(),motion_.peak()};
    if(gripSequence_){blockedSequence_=gripSequence_;blockedHand_=hand_;}
    const auto cleanup=releaseControl();motion_.reset();hand_=Hand::None;gripSequence_=0;locked_=rackLatched_=rackPending_=false;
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
    if((control_||inputGate_)&&firing!=firing_)return clear();
    firing_=firing;
    parts::WeaponPartGripStateV1 grip;
    Hand holding=Hand::None;
    for(auto hand:{Hand::Left,Hand::Right}) {
        parts::WeaponPartGripStateV1 candidate;
        if(api_.parts->getWeaponPartGripStateV1(api_.owner,hand,&candidate)==Status::Ok&&candidate.active&&candidate.attachOnly&&candidate.gripSequence&&
            candidate.weaponGenerationKey==binding_.generation&&candidate.providerOwnerToken==api_.owner&&candidate.providerGroupId==group&&hand!=firing){
            holding=hand;grip=candidate;break;
        }
    }
    if(holding==blockedHand_&&grip.gripSequence==blockedSequence_)holding=Hand::None;
    SlideUpdate event;
    if(motion_.held()&&(holding!=hand_||grip.gripSequence!=gripSequence_)) {
        motion_.release();event={SlideEvent::Released,"spring return",0,motion_.progress(),motion_.peak()};
    }
    if(holding==Hand::None&&!motion_.active()&&!drive_)return event;

    parts::SourcePoseV1 anchor;
    const auto anchorStatus=api_.parts->querySourcePose(api_.owner,binding_.generation,binding_.anchorKey,&anchor);
    if(anchorStatus!=Status::Ok||!validTransform(anchor.world)||!validTransform(anchor.weaponRootLocal))return fail("weapon coordinate frame unavailable",static_cast<std::uint32_t>(anchorStatus));

    if(holding!=Hand::None&&!motion_.held()) {
        hands::HandFrameV1 hand;
        if(!readHand(frame,holding,hand))return fail("tracked hand unavailable");
        hand_=holding;gripSequence_=grip.gripSequence;firing_=firing;closing_=false;
        motion_.begin(*profile_,transformPoint(inverse(anchor.world),position(hand.transform)));
        if(locked_)rackLatched_=true;
        event={SlideEvent::Grabbed,"using full exported follower curves",0,motion_.progress(),motion_.peak()};
    }
    if(!std::isfinite(frame.deltaSeconds)||frame.deltaSeconds<0)return fail("invalid frame timing");
    if(motion_.held()) {
        hands::HandFrameV1 hand;
        if(!readHand(frame,hand_,hand))return fail("tracked hand lost while pulling");
        motion_.pull(transformPoint(inverse(anchor.world),position(hand.transform)));
        if(locked_&&manualUnlock_&&motion_.overpulled())locked_=false;
        if(locked_)motion_.holdOpen();
        if(!rackLatched_&&motion_.progress()>=.98f){rackPending_=true;rackLatched_=true;}
        if(motion_.progress()<.5f)rackLatched_=false;
    }else if(locked_)motion_.holdOpen();
    else motion_.tick(frame.deltaSeconds);

    // The slide-only path leases PAPER for its gesture. A full reload session
    // owns that lease externally and keeps it after the slide returns.
    if(!api_.externalControl) {
        paper::physical_reload::Request request;
        request.weaponFormId=binding_.weaponForm;request.weaponGenerationKey=binding_.generation;
        request.observedFrame=paperState.frameIndex;request.worldGeneration=frame.worldGeneration;
        request.skeletonGeneration=frame.skeletonGeneration;request.rockProviderGeneration=frame.providerGeneration;
        request.paperProviderGeneration=paperState.paperProviderGeneration;
        const auto paperResult=api_.paper->acquire(api_.paperOwner,&request);
        if(paperResult!=paper::api::PaperResultV1::Ok)return fail("PAPER declined slide control",static_cast<std::uint32_t>(paperResult));
        control_=true;
    }
    input::HandInputSuppressionRequestV1 suppress;
    suppress.hand=firing_;suppress.leaseFrames=2;
    suppress.flags=static_cast<std::uint32_t>(input::HandInputSuppressionFlagV1::SuppressOpenVrGameInput);
    suppress.worldGeneration=frame.worldGeneration;suppress.skeletonGeneration=frame.skeletonGeneration;suppress.providerGeneration=frame.providerGeneration;
    const auto suppressed=api_.input->setHandInputSuppressionV1(api_.owner,&suppress);
    if(suppressed!=Status::Ok)return fail("firing-hand input gate declined",static_cast<std::uint32_t>(suppressed));
    inputGate_=true;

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
            if(closing_) {
                const auto peak=motion_.peak();const auto cleanup=releaseControl();if(cleanup)return fail("closed-pose cleanup incomplete",cleanup);
                motion_.reset();rackLatched_=false;gripSequence_=0;hand_=firing_=Hand::None;
                return {SlideEvent::Returned,"all followers reached closed pose",0,0,peak};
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
        drive.targetTransform=compose(anchor.weaponRootLocal,transform(sampleSlide(*profile_,track,motion_.progress())));
        std::memcpy(drive.sourceName,profile_->tracks[track].name.c_str(),profile_->tracks[track].name.size()+1);
    }
    const auto submitted=api_.parts->setWeaponPartDriveTargetsV1(api_.owner,drives.data(),count);
    if(submitted!=Status::Ok)return fail("part drive submission failed",static_cast<std::uint32_t>(submitted));
    if(!drive_)firstDriveFrame_=frame.frameIndex;
    drive_=true;lastDriveFrame_=frame.frameIndex;closing_=!motion_.active();return event;
}
}
