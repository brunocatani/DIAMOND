#pragma once
#include "SlideMotion.h"
#include "AmmoState.h"
#include <RPSUIFrameworkApi.h>
#include <algorithm>
#include <cmath>

namespace diamond {
struct WeaponHudPose {rpsui::sdk::PanelPoseV1 pose;float opacity{};bool valid{};};
// Same inspection gate as RPS HUD: weapon-fixed plane, transparent at 60 deg,
// subtle full opacity at 45 deg. Looking never rotates the indicator itself.
inline WeaponHudPose weaponHudPose(const rock::api::Transform& weapon,const rock::api::Transform& palmInWeapon,const Point& head) noexcept {
    if(!validTransform(weapon)||!validTransform(palmInWeapon))return {};
    const auto seat=compose(weapon,palmInWeapon);Point marker{seat.translate[0],seat.translate[1],seat.translate[2]};
    const Point side{-seat.rotate[3],-seat.rotate[4],-seat.rotate[5]},weaponUp{weapon.rotate[6],weapon.rotate[7],weapon.rotate[8]};
    for(int i=0;i<3;++i)marker[i]+=side[i]*3.f;
    const auto normalize=[](Point& p){const auto length=std::hypot(p[0],p[1],p[2]);if(!std::isfinite(length)||length<.0001f)return false;for(auto& v:p)v/=length;return true;};
    const auto cross=[](const Point& a,const Point& b)->Point{return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};};
    Point toHead;for(int i=0;i<3;++i)toHead[i]=head[i]-marker[i];if(!normalize(toHead))return {};
    auto right=cross(weaponUp,side);if(!normalize(right))return {};auto up=cross(side,right);if(!normalize(up))return {};
    WeaponHudPose out;out.valid=true;
    std::copy(marker.begin(),marker.end(),out.pose.center);std::copy(right.begin(),right.end(),out.pose.right);
    std::copy(up.begin(),up.end(),out.pose.up);std::copy(side.begin(),side.end(),out.pose.front);
    out.pose.physicalWidth=4.5f;out.pose.physicalHeight=4.5f*480.f/1024.f;
    const float facing=side[0]*toHead[0]+side[1]*toHead[1]+side[2]*toHead[2];
    out.opacity=.55f*std::clamp((facing-.5f)/(.70710678f-.5f),0.f,1.f);return out;
}
}
