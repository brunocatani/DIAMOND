#include "MagazineHands.h"
#include <algorithm>

namespace diamond {
using namespace rock::api;
void MagazineHands::profiles(std::span<const WorldMagazineGrip> values) noexcept {
    profiles_={};std::copy_n(values.begin(),std::min(values.size(),profiles_.size()),profiles_.begin());
}
bool MagazineHands::clear() noexcept {
    const auto released=[](Status s){return s==Status::Ok||s==Status::OwnerNotRegistered||s==Status::OwnerRevoked;};
    if(target_&&released(grab_->clearHeldObjectTarget(owner_,Hand::Left)))target_=false;
    if(pose_&&released(animation_->clearHandVisualAuthorityV1(owner_,Hand::Left)))pose_=false;
    return !target_&&!pose_;
}
bool MagazineHands::update(const core::SnapshotV1& frame,bool reloadOwnsHand) {
    if(reloadOwnsHand) {
        // Same provider owner: the insertion driver has already renewed both
        // leases this frame. Transfer bookkeeping without clearing its work.
        target_=pose_=false;return true;
    }
    const auto writes=static_cast<std::uint32_t>(core::LifecycleFlag::PhysicsWriteAllowed)|static_cast<std::uint32_t>(core::LifecycleFlag::VisualWriteAllowed);
    if(!frame.providerReady||!frame.frikSkeletonReady||frame.menuBlocking||frame.configBlocking||(frame.lifecycleFlags&writes)!=writes)return clear();
    grab::HandInteractionStateV1 held;
    if(grab_->v1_2.v1_1.v1.getHandInteractionStateV1(owner_,Hand::Left,&held)!=Status::Ok||!(held.flags&(1u<<3)))return clear();
    if(held.worldGeneration!=frame.worldGeneration||held.skeletonGeneration!=frame.skeletonGeneration||held.providerGeneration!=frame.providerGeneration||
        held.frameIndex>frame.frameIndex||frame.frameIndex-held.frameIndex>1)return clear();
    references::ReferenceQueryV1 query;query.referenceFormId=held.targetFormId;query.worldGeneration=frame.worldGeneration;
    query.skeletonGeneration=frame.skeletonGeneration;query.providerGeneration=frame.providerGeneration;
    references::ReferenceInteractionV1 reference;
    if(refs_->queryReferenceInteractionV1(owner_,&query,&reference)!=Status::Ok)return clear();
    const auto found=std::find_if(profiles_.begin(),profiles_.end(),[&](const auto& entry){return entry.baseForm&&entry.baseForm==reference.baseFormId&&entry.profile;});
    if(found==profiles_.end())return clear();
    hands::HandFrameV1 hand;grab::v1_3::HeldObjectPose body;
    if(hands_->getHandFrameV1(owner_,Hand::Left,&hand)!=Status::Ok||!(hand.flags&1)||hand.frameIndex!=frame.frameIndex||
        hand.worldGeneration!=frame.worldGeneration||hand.skeletonGeneration!=frame.skeletonGeneration||hand.providerGeneration!=frame.providerGeneration||
        grab_->getHeldObjectPose(owner_,Hand::Left,&body)!=Status::Ok||body.referenceFormId!=held.targetFormId||body.gripSequence!=held.gripSequence)return clear();
    const auto& profile=*found->profile;
    grab::v1_3::HeldObjectTarget target;target.hand=Hand::Left;target.referenceFormId=held.targetFormId;target.gripSequence=held.gripSequence;
    if(grab_->v1_2.v1_1.v1.getSample(owner_,&target.sample)!=Status::Ok)return clear();
    target.rootWorld=compose(hand.transform,inverse(profile.handInMagazine));
    if(grab_->setHeldObjectTarget(owner_,&target)!=Status::Ok){clear();return false;}target_=true;
    animation::HandVisualAuthorityRequestV1 pose;pose.hand=Hand::Left;pose.flags=3;pose.priority=100;pose.leaseFrames=2;
    pose.worldGeneration=frame.worldGeneration;pose.skeletonGeneration=frame.skeletonGeneration;pose.providerGeneration=frame.providerGeneration;
    pose.worldTransform=compose(body.rootWorld,profile.handInMagazine);pose.fingerLocalTransformMask=32767;
    std::copy(profile.fingers.begin(),profile.fingers.end(),pose.fingerLocalTransforms);
    if(animation_->setHandVisualAuthorityV1(owner_,&pose)!=Status::Ok){clear();return false;}pose_=true;return true;
}
}
