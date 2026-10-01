#include "WeaponHUD.h"
#include "NativeAmmoHUD.h"
#include "PalmSample.h"
#include <cassert>
#include <limits>

int main() {
    using namespace diamond;using namespace rock::api;
    const auto identity=transform(Pose{});auto palm=identity;palm.translate[0]=3;
    const auto face=weaponHudPose(identity,palm,{3,-20,0},{0,0,3}),back=weaponHudPose(identity,palm,{3,20,0},{0,0,3});
    assert(face.valid&&std::abs(face.opacity-.55f)<.0001f&&back.valid&&back.opacity==0);
    const auto side=weaponHudPose(identity,palm,{30,-5,0},{0,0,3}),faded=weaponHudPose(identity,palm,{15,-13,0},{0,0,3});
    assert(side.opacity==0&&faded.opacity>0&&faded.opacity<face.opacity);
    for(int i=0;i<3;++i){assert(face.pose.front[i]==back.pose.front[i]&&face.pose.up[i]==back.pose.up[i]);}
    const auto rolled=transform({{50,60,70},{0,.70710678f,0,.70710678f},1});
    const auto roll=weaponHudPose(rolled,palm,transformPoint(rolled,{3,-20,0}),{0,0,3});
    assert(roll.valid&&std::abs(roll.opacity-.55f)<.001f&&std::abs(roll.pose.up[0])>.99f);
    assert(!weaponHudPose(identity,palm,{std::numeric_limits<float>::quiet_NaN(),0,0},{0,0,3}).valid);
    // Offset axes stay attached to the weapon, including signed edits and roll.
    const Point offset{2,-4,8};
    const auto shifted=weaponHudPose(identity,palm,{5,-20,-4},offset);
    assert(shifted.valid&&shifted.pose.center[0]==5&&shifted.pose.center[1]==-8&&shifted.pose.center[2]==-4);
    const auto shiftedRoll=weaponHudPose(rolled,palm,transformPoint(rolled,{5,-20,-4}),offset);
    const auto expected=transformPoint(rolled,{5,-8,-4});
    for(int i=0;i<3;++i)assert(std::abs(shiftedRoll.pose.center[i]-expected[i])<.001f);
    const auto flush=weaponHudPose(identity,palm,{3,-20,0},{0,0,0});assert(flush.pose.center[1]==0);
    const auto outside=weaponHudPose(identity,palm,{3,-20,0},{0,0,6});assert(outside.pose.center[1]==-6);
    assert(!weaponHudPose(identity,palm,{3,-20,0},{0,std::numeric_limits<float>::infinity(),6}).valid);

    // ROCK suppresses dominant-hand collision while the firing grip is held.
    // That does not invalidate its current palm transform for a HUD.
    core::SnapshotV1 frame;frame.frameIndex=77;frame.worldGeneration=1;frame.skeletonGeneration=2;frame.providerGeneration=3;
    SampleV1 publication;publication.frameIndex=77;publication.worldGeneration=1;publication.skeletonGeneration=2;publication.providerGeneration=3;
    using Flag=collision::PlayerColliderFlagV1;
    collision::PlayerColliderDescriptorV1 collider;collider.hand=Hand::Right;collider.frameIndex=77;collider.transform=palm;
    collider.flags=static_cast<unsigned>(Flag::Valid)|static_cast<unsigned>(Flag::PrimaryPalmAnchor)|static_cast<unsigned>(Flag::TransformValid)|
        static_cast<unsigned>(Flag::LifecycleAllowed)|static_cast<unsigned>(Flag::CollisionSuppressed)|static_cast<unsigned>(Flag::FilterKnown);
    std::array colliders{collider};
    assert(!palmSample(colliders,publication,frame,Hand::Right)); // pouch eligibility is unchanged
    const auto visual=palmSample(colliders,publication,frame,Hand::Right,PalmSampleUse::Visual);assert(visual);
    WeaponHudAnchor anchor;
    assert(!anchor.update(41,Hand::Right,identity,&*visual,false)); // a detached free hand cannot define the weapon marker
    const auto* seated=anchor.update(41,Hand::Right,identity,&*visual,true);assert(seated);
    const auto seatedPose=*seated;
    auto freeHand=palm;freeHand.translate[0]+=100;
    assert(anchor.update(41,Hand::Right,rolled,&freeHand,false)->translate[0]==seatedPose.translate[0]);
    assert(anchor.update(41,Hand::Right,rolled,nullptr,false)); // stored weapon-local anchor outlives collision filters / free-hand movement
    const auto movedHud=weaponHudPose(rolled,*anchor.update(41,Hand::Right,rolled,nullptr,false),transformPoint(rolled,{3,-20,0}),{0,0,3});
    assert(movedHud.valid&&std::abs(movedHud.opacity-.55f)<.001f);
    assert(!anchor.update(42,Hand::Right,rolled,nullptr,false));
    assert(!anchor.update(42,Hand::Left,rolled,&freeHand,false));
    assert(anchor.update(42,Hand::Left,rolled,&freeHand,true));anchor.clear();
    assert(!anchor.update(42,Hand::Left,rolled,nullptr,false));
    colliders[0].flags&=~static_cast<unsigned>(Flag::LifecycleAllowed);
    assert(!palmSample(colliders,publication,frame,Hand::Right,PalmSampleUse::Visual));colliders[0]=collider;
    --colliders[0].frameIndex;assert(!palmSample(colliders,publication,frame,Hand::Right,PalmSampleUse::Visual));colliders[0]=collider;
    ++publication.skeletonGeneration;assert(!palmSample(colliders,publication,frame,Hand::Right,PalmSampleUse::Visual));--publication.skeletonGeneration;
    const std::array duplicate{collider,collider};assert(!palmSample(duplicate,publication,frame,Hand::Right,PalmSampleUse::Visual));

    native_ammo_hud::VisibilityLease lease;
    assert(lease.visible(true,100)&&!lease.visible(false,100));
    lease.publish(true,100);assert(!lease.visible(true,349)&&lease.visible(true,350));
    lease.publish(true,200);lease.publish(false,201);assert(lease.visible(true,201)&&!lease.visible(false,201));
}
