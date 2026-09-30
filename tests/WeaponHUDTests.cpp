#include "WeaponHUD.h"
#include "NativeAmmoHUD.h"
#include <cassert>
#include <limits>

int main() {
    using namespace diamond;using namespace rock::api;
    const auto identity=transform(Pose{});auto palm=identity;palm.translate[0]=3;
    const auto face=weaponHudPose(identity,palm,{3,-20,0}),back=weaponHudPose(identity,palm,{3,20,0});
    assert(face.valid&&std::abs(face.opacity-.55f)<.0001f&&back.valid&&back.opacity==0);
    const auto side=weaponHudPose(identity,palm,{30,-5,0}),faded=weaponHudPose(identity,palm,{15,-13,0});
    assert(side.opacity==0&&faded.opacity>0&&faded.opacity<face.opacity);
    for(int i=0;i<3;++i){assert(face.pose.front[i]==back.pose.front[i]&&face.pose.up[i]==back.pose.up[i]);}
    const auto rolled=transform({{50,60,70},{0,.70710678f,0,.70710678f},1});
    const auto roll=weaponHudPose(rolled,palm,transformPoint(rolled,{3,-20,0}));
    assert(roll.valid&&std::abs(roll.opacity-.55f)<.001f&&std::abs(roll.pose.up[0])>.99f);
    assert(!weaponHudPose(identity,palm,{std::numeric_limits<float>::quiet_NaN(),0,0}).valid);

    native_ammo_hud::VisibilityLease lease;
    assert(lease.visible(true,100)&&!lease.visible(false,100));
    lease.publish(true,100);assert(!lease.visible(true,349)&&lease.visible(true,350));
    lease.publish(true,200);lease.publish(false,201);assert(lease.visible(true,201)&&!lease.visible(false,201));
}
