#include "WeaponHUD.h"
#include "NativeAmmoHUD.h"
#include "PalmSample.h"
#include <cassert>
#include <limits>

int main() {
    using namespace diamond;using namespace rock::api;
    const auto identity=transform(Pose{});auto palm=identity;palm.translate[1]=3;
    const auto face=weaponHudPose(identity,palm,{-20,3,0},{0,0,3}),back=weaponHudPose(identity,palm,{20,3,0},{0,0,3});
    assert(face.valid&&std::abs(face.opacity-.55f)<.0001f&&back.valid&&back.opacity==0);
    const auto side=weaponHudPose(identity,palm,{-5,30,0},{0,0,3}),faded=weaponHudPose(identity,palm,{-13,15,0},{0,0,3});
    assert(side.opacity==0&&faded.opacity>0&&faded.opacity<face.opacity);
    for(int i=0;i<3;++i){assert(face.pose.front[i]==back.pose.front[i]&&face.pose.up[i]==back.pose.up[i]);}
    const auto rolled=transform({{50,60,70},{0,.70710678f,0,.70710678f},1});
    const auto roll=weaponHudPose(rolled,palm,transformPoint(rolled,{-20,3,0}),{0,0,3});
    assert(roll.valid&&std::abs(roll.opacity-.55f)<.001f&&std::abs(roll.pose.up[0])>.99f);
    assert(!weaponHudPose(identity,palm,{std::numeric_limits<float>::quiet_NaN(),0,0},{0,0,3}).valid);
    // Offset axes stay attached to the weapon, including signed edits and roll.
    const Point offset{2,-4,8};
    const auto shifted=weaponHudPose(identity,palm,{-20,1,-4},offset);
    assert(shifted.valid&&shifted.pose.center[0]==-8&&shifted.pose.center[1]==1&&shifted.pose.center[2]==-4);
    const auto shiftedRoll=weaponHudPose(rolled,palm,transformPoint(rolled,{-20,1,-4}),offset);
    const auto expected=transformPoint(rolled,{-8,1,-4});
    for(int i=0;i<3;++i)assert(std::abs(shiftedRoll.pose.center[i]-expected[i])<.001f);
    const auto flush=weaponHudPose(identity,palm,{-20,3,0},{0,0,0});assert(flush.pose.center[0]==0);
    const auto outside=weaponHudPose(identity,palm,{-20,3,0},{0,0,6});assert(outside.pose.center[0]==-6);
    assert(!weaponHudPose(identity,palm,{-20,3,0},{0,std::numeric_limits<float>::infinity(),6}).valid);

    // Different authored wrist tilts at the same grip must have exactly the
    // same side plane, offset position and visibility, even after weapon roll.
    // The 90-degree case used to make the palm-facing normal parallel to up.
    for(const Point axis:std::array<Point,3>{{{1,0,0},{0,1,0},{0,0,1}}})for(float degrees:{30.f,90.f,180.f}) {
        const float halfAngle=degrees*3.14159265358979323846f/360.f;
        const auto sine=std::sin(halfAngle);
        const auto tilted=transform({{0,3,0},{axis[0]*sine,axis[1]*sine,axis[2]*sine,std::cos(halfAngle)},1});
        for(const auto& weapon:std::array{identity,rolled}) {
            const auto head=transformPoint(weapon,{-20,1,-4});
            const auto baseline=weaponHudPose(weapon,palm,head,offset);
            const auto authored=weaponHudPose(weapon,tilted,head,offset);
            assert(authored.valid&&std::abs(authored.opacity-baseline.opacity)<.0001f);
            for(int i=0;i<3;++i) {
                assert(std::abs(authored.pose.center[i]-baseline.pose.center[i])<.0001f);
                assert(std::abs(authored.pose.front[i]-baseline.pose.front[i])<.0001f);
                assert(std::abs(authored.pose.right[i]-baseline.pose.right[i])<.0001f);
                assert(std::abs(authored.pose.up[i]-baseline.pose.up[i])<.0001f);
            }
        }
    }
    assert(face.pose.front[0]==-1&&face.pose.front[1]==0&&face.pose.front[2]==0);
    assert(face.pose.right[0]==0&&face.pose.right[1]==-1&&face.pose.right[2]==0);
    assert(face.pose.up[0]==0&&face.pose.up[1]==0&&face.pose.up[2]==1);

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
    const auto movedHud=weaponHudPose(rolled,*anchor.update(41,Hand::Right,rolled,nullptr,false),transformPoint(rolled,{-20,3,0}),{0,0,3});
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
