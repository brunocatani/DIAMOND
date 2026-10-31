#include "MagazineHands.h"
#include <cassert>
#include <cmath>
using namespace rock::api;
namespace {
core::SnapshotV1 frame;
bool held=true,driveActive{},poseActive{};
std::uint32_t base=100;
unsigned clears{};
Hand heldHand=Hand::Left;
Transform raw,physical;
grab::v1_3::HeldObjectTarget target;
animation::HandVisualAuthorityRequestV1 pose;
Status ROCK_CALL interaction(OwnerToken,Hand h,grab::HandInteractionStateV1* out) noexcept {
    *out={};out->flags=held&&h==heldHand?9:1;out->hand=h;out->targetFormId=99;out->gripSequence=44;
    out->frameIndex=frame.frameIndex;out->worldGeneration=frame.worldGeneration;out->skeletonGeneration=frame.skeletonGeneration;out->providerGeneration=frame.providerGeneration;return Status::Ok;
}
Status ROCK_CALL reference(OwnerToken,const references::ReferenceQueryV1* query,references::ReferenceInteractionV1* out) noexcept {
    assert(query->referenceFormId==99);*out={};out->baseFormId=base;return Status::Ok;
}
Status ROCK_CALL hand(OwnerToken,Hand h,hands::HandFrameV1* out) noexcept {
    *out={};out->flags=1;out->hand=h;out->transform=raw;out->frameIndex=frame.frameIndex;
    out->worldGeneration=frame.worldGeneration;out->skeletonGeneration=frame.skeletonGeneration;out->providerGeneration=frame.providerGeneration;return Status::Ok;
}
Status ROCK_CALL sample(OwnerToken,SampleV1* out) noexcept {*out={};out->frameIndex=frame.frameIndex;return Status::Ok;}
Status ROCK_CALL body(OwnerToken,Hand h,grab::v1_3::HeldObjectPose* out) noexcept {*out={};out->hand=h;out->referenceFormId=99;out->gripSequence=44;out->rootWorld=physical;return Status::Ok;}
Status ROCK_CALL drive(OwnerToken,const grab::v1_3::HeldObjectTarget* request) noexcept {target=*request;driveActive=true;assert(!request->connectedWeaponFormId);return Status::Ok;}
Status ROCK_CALL fingers(OwnerToken,const animation::HandVisualAuthorityRequestV1* request) noexcept {pose=*request;poseActive=true;return Status::Ok;}
Status ROCK_CALL clearDrive(OwnerToken,Hand h) noexcept {if(target.hand==h)driveActive=false;++clears;return Status::Ok;}
Status ROCK_CALL clearPose(OwnerToken,Hand h) noexcept {if(pose.hand==h)poseActive=false;++clears;return Status::Ok;}
void near(const Transform& a,const Transform& b) {for(int i=0;i<3;++i)assert(std::abs(a.translate[i]-b.translate[i])<.002f);for(int i=0;i<9;++i)assert(std::abs(a.rotate[i]-b.rotate[i])<.002f);}
}
int main(int argc,char** argv) {
    using namespace diamond;assert(argc==2);const auto profiles=loadMagazines(argv[1]);
    grab::v1_3::Api grab{};grab.v1_2.v1_1.v1.getHandInteractionStateV1=&interaction;grab.v1_2.v1_1.v1.getSample=&sample;
    grab.getHeldObjectPose=&body;grab.setHeldObjectTarget=&drive;grab.clearHeldObjectTarget=&clearDrive;
    references::ApiV1 refs{};refs.queryReferenceInteractionV1=&reference;
    hands::ApiV1 hands{};hands.getHandFrameV1=&hand;
    animation::ApiV1 animation{};animation.setHandVisualAuthorityV1=&fingers;animation.clearHandVisualAuthorityV1=&clearPose;
    MagazineHands grips;grips.connect(1,&grab,&hands,&refs,&animation);
    std::array<WorldMagazineGrip,128> bindings{};unsigned i=0;for(const auto& profile:profiles)for(int alternate=0;alternate<2;++alternate){bindings[i]={100+i,&profile};++i;}
    grips.profiles(std::span(bindings).first(i));
    frame.frameIndex=10;frame.worldGeneration=1;frame.skeletonGeneration=2;frame.providerGeneration=3;frame.providerReady=frame.frikSkeletonReady=1;
    frame.lifecycleFlags=static_cast<std::uint32_t>(core::LifecycleFlag::PhysicsWriteAllowed)|static_cast<std::uint32_t>(core::LifecycleFlag::VisualWriteAllowed);
    raw=transform({{12,44,-9},{0,0,.70710678f,.70710678f},1});physical=transform({{10,40,-8},{0,0,0,1},1});
    for(const auto& entry:std::span(bindings).first(i))for(const auto side:{Hand::Left,Hand::Right}) {
        if(side==Hand::Right&&entry.profile->rightGrip.hand!=Hand::Right)continue;
        heldHand=side;
        base=entry.baseForm;assert(grips.update(frame,false)&&driveActive&&poseActive);
        near(target.rootWorld,compose(raw,inverse(magazineHand(*entry.profile,side))));
        near(pose.worldTransform,compose(physical,magazineHand(*entry.profile,side)));
        assert(pose.fingerLocalTransformMask==32767&&pose.hand==side);
        for(int j=0;j<15;++j)near(pose.fingerLocalTransforms[j],side==Hand::Left?entry.profile->fingers[j]:entry.profile->rightGrip.fingers[j]);
    }
    const auto before=clears;assert(grips.update(frame,heldHand,Hand::None)&&clears==before&&driveActive&&poseActive); // guide handoff must not clear
    assert(grips.update(frame,false));frame.menuBlocking=true;assert(grips.update(frame,false)&&!driveActive&&!poseActive);
    frame.menuBlocking=false;assert(grips.update(frame,false));held=false;assert(grips.update(frame,false)&&!driveActive&&!poseActive);
    held=true;base=99999;assert(grips.update(frame,false)&&!driveActive&&!poseActive);
    // The saved testbed roster exposed the old fixed catalog: 1,468 objects.
    // Exercise the actual authored fits through the provider contract, including
    // unsorted registration, caller-buffer lifetime, and catalog replacement.
    constexpr std::size_t rosterObjects=1468;
    {
        std::vector<WorldMagazineGrip> roster;
        for(std::size_t n=rosterObjects;n-->0;)roster.push_back({static_cast<std::uint32_t>(200+n),&profiles[n%profiles.size()]});
        roster.push_back({0,&profiles.front()});roster.push_back({200,nullptr});
        grips.profiles(roster);
    }
    heldHand=Hand::Left;
    for(const auto n:{std::size_t{0},rosterObjects/2,rosterObjects-1}) {
        base=static_cast<std::uint32_t>(200+n);
        assert(grips.update(frame,false)&&driveActive&&poseActive);
        near(target.rootWorld,compose(raw,inverse(magazineHand(profiles[n%profiles.size()],heldHand))));
    }
    const std::array duplicates{WorldMagazineGrip{200,&profiles.front()},WorldMagazineGrip{200,&profiles.back()}};
    grips.profiles(duplicates);base=200;
    assert(grips.update(frame,false)&&driveActive&&poseActive);
    near(target.rootWorld,compose(raw,inverse(magazineHand(profiles.front(),heldHand))));
    base=static_cast<std::uint32_t>(199+rosterObjects);
    assert(grips.update(frame,false)&&!driveActive&&!poseActive);
    grips.profiles({});base=200;
    assert(grips.update(frame,false)&&!driveActive&&!poseActive);
}
