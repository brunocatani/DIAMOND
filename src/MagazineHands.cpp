#include "AuthoredGripPriority.h"
#include "MagazineHands.h"
#include <algorithm>

namespace diamond {
using namespace rock::api;
void MagazineHands::profiles(std::span<const WorldMagazineGrip> values) {
    std::vector<WorldMagazineGrip> next(values.begin(),values.end());
    std::erase_if(next,[](const auto& entry){return !entry.baseForm||!entry.profile;});
    // Preserve the first registered fit if a source supplies duplicate forms.
    std::stable_sort(next.begin(),next.end(),[](const auto& a,const auto& b){return a.baseForm<b.baseForm;});
    profiles_.swap(next);
}
bool MagazineHands::clear() noexcept {const bool left=clearHand(Hand::Left),right=clearHand(Hand::Right);return left&&right;}
bool MagazineHands::clearHand(Hand side) noexcept {
    const auto i=side==Hand::Left?0:1;
    const auto released=[](Status s){return s==Status::Ok||s==Status::OwnerNotRegistered||s==Status::OwnerRevoked;};
    if(target_[i]&&released(grab_->clearHeldObjectTarget(owner_,side)))target_[i]=false;
    if(pose_[i]&&released(animation_->clearHandVisualAuthority(owner_,side)))pose_[i]=false;
    return !target_[i]&&!pose_[i];
}
bool MagazineHands::update(const core::Snapshot& frame,Hand reloadHand,Hand operatingHand) {
    const bool left=updateHand(frame,Hand::Left,reloadHand==Hand::Left||operatingHand==Hand::Left);
    const bool right=updateHand(frame,Hand::Right,reloadHand==Hand::Right||operatingHand==Hand::Right);return left&&right;
}
bool MagazineHands::updateHand(const core::Snapshot& frame,Hand side,bool reloadOwnsHand) {
    const auto i=side==Hand::Left?0:1;
    if(reloadOwnsHand) {
        // Same provider owner: the insertion driver has already renewed both
        // leases this frame. Transfer bookkeeping without clearing its work.
        target_[i]=pose_[i]=false;return true;
    }
    const auto writes=static_cast<std::uint32_t>(core::LifecycleFlag::PhysicsWriteAllowed)|static_cast<std::uint32_t>(core::LifecycleFlag::VisualWriteAllowed);
    if(!frame.providerReady||!frame.frikSkeletonReady||frame.menuBlocking||frame.configBlocking||(frame.lifecycleFlags&writes)!=writes)return clearHand(side);
    grab::HandInteractionState held;
    if(grab_->getHandInteractionState(owner_,side,&held)!=Status::Ok||!(held.flags&(1u<<3)))return clearHand(side);
    if(held.worldGeneration!=frame.sample.worldGeneration||held.skeletonGeneration!=frame.sample.skeletonGeneration||held.providerGeneration!=frame.sample.providerGeneration||
        held.frameIndex>frame.sample.frameIndex||frame.sample.frameIndex-held.frameIndex>1)return clearHand(side);
    grab::ReferenceQuery query;query.referenceFormId=held.targetFormId;query.worldGeneration=frame.sample.worldGeneration;
    query.skeletonGeneration=frame.sample.skeletonGeneration;query.providerGeneration=frame.sample.providerGeneration;
    grab::ReferenceInteraction reference;
    if(grab_->queryReferenceInteraction(owner_,&query,&reference)!=Status::Ok)return clearHand(side);
    const auto found=std::lower_bound(profiles_.begin(),profiles_.end(),reference.baseFormId,
        [](const auto& entry,std::uint32_t base){return entry.baseForm<base;});
    if(found==profiles_.end()||found->baseForm!=reference.baseFormId)return clearHand(side);
    hands::HandFrame hand;grab::HeldObjectPose body;
    if(hands_->getHandFrame(owner_,side,&hand)!=Status::Ok||!(hand.flags&1)||hand.sample.frameIndex!=frame.sample.frameIndex||
        hand.sample.worldGeneration!=frame.sample.worldGeneration||hand.sample.skeletonGeneration!=frame.sample.skeletonGeneration||hand.sample.providerGeneration!=frame.sample.providerGeneration||
        grab_->getHeldObjectPose(owner_,side,&body)!=Status::Ok||body.referenceFormId!=held.targetFormId||body.gripSequence!=held.gripSequence)return clearHand(side);
    const auto& profile=*found->profile;
    if(side==Hand::Right&&profile.rightGrip.hand!=Hand::Right)return clearHand(side);
    grab::HeldObjectTarget target;target.hand=side;target.referenceFormId=held.targetFormId;target.gripSequence=held.gripSequence;
    if(grab_->getSample(owner_,&target.sample)!=Status::Ok)return clearHand(side);
    target.rootWorld=compose(hand.transform,inverse(magazineHand(profile,side)));
    if(grab_->setHeldObjectTarget(owner_,&target)!=Status::Ok){clearHand(side);return false;}target_[i]=true;
    animation::HandVisualAuthorityRequest pose;pose.hand=side;pose.flags=3;pose.priority=kAuthoredGripPriority;pose.leaseFrames=2;
    pose.worldGeneration=frame.sample.worldGeneration;pose.skeletonGeneration=frame.sample.skeletonGeneration;pose.providerGeneration=frame.sample.providerGeneration;
    pose.worldTransform=compose(body.rootWorld,magazineHand(profile,side));pose.fingerLocalTransformMask=32767;
    const auto& fingers=side==Hand::Left?profile.fingers:profile.rightGrip.fingers;
    std::copy(fingers.begin(),fingers.end(),pose.fingerLocalTransforms);
    if(animation_->setHandVisualAuthority(owner_,&pose)!=Status::Ok){clearHand(side);return false;}pose_[i]=true;return true;
}
}
