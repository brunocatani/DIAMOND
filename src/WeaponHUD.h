#pragma once
#include "SlideMotion.h"
#include "AmmoState.h"
#include <RPSUIFrameworkApi.h>
#include <algorithm>
#include <cmath>

namespace diamond {
// Capture only an attached firing palm, then follow the weapon independently
// of transient hand collision filters and later operating-hand movement.
class WeaponHudAnchor {
public:
    void clear() noexcept {*this={};}
    const rock::api::Transform* update(std::uint64_t generation,rock::api::Hand hand,
        const rock::api::Transform& weapon,const rock::api::Transform* palm,bool firingAttached) noexcept {
        if(!generation||(hand!=rock::api::Hand::Right&&hand!=rock::api::Hand::Left)||!validTransform(weapon)){clear();return nullptr;}
        if(generation_!=generation||hand_!=hand)clear();
        if(!generation_) {
            if(!firingAttached||!palm||!validTransform(*palm))return nullptr;
            inWeapon_=compose(inverse(weapon),*palm);generation_=generation;hand_=hand;
        }
        return &inWeapon_;
    }
private:
    std::uint64_t generation_{};
    rock::api::Hand hand_{rock::api::Hand::None};
    rock::api::Transform inWeapon_;
};
struct WeaponHudPose {rpsui::sdk::PanelPoseV1 pose;float opacity{};bool valid{};};
inline WeaponHudPose looseMagazineHudPose(const Point& center,float radius,const Point& head) noexcept {
    WeaponHudPose result;
    if(!std::isfinite(radius)||radius<0)return result;
    Point marker=center;marker[2]+=radius+1.5f;
    Point front;float length{};for(int i=0;i<3;++i){front[i]=head[i]-marker[i];length+=front[i]*front[i];}
    length=std::sqrt(length);if(!std::isfinite(length)||length<.001f)return result;for(auto& v:front)v/=length;
    Point right{-front[1],front[0],0};const auto horizontal=std::hypot(right[0],right[1]);
    if(horizontal<.001f)right={1,0,0};else for(auto& v:right)v/=horizontal;
    Point up{front[1]*right[2]-front[2]*right[1],front[2]*right[0]-front[0]*right[2],front[0]*right[1]-front[1]*right[0]};
    std::copy(marker.begin(),marker.end(),result.pose.center);std::copy(front.begin(),front.end(),result.pose.front);
    std::copy(right.begin(),right.end(),result.pose.right);std::copy(up.begin(),up.end(),result.pose.up);
    result.pose.physicalWidth=4.5f;result.pose.physicalHeight=4.5f*480.f/1024.f;result.opacity=.55f;result.valid=true;return result;
}
// Same inspection gate as RPS HUD: weapon-fixed plane, transparent at 60 deg,
// subtle full opacity at 45 deg. Looking never rotates the indicator itself.
inline WeaponHudPose weaponHudPose(const rock::api::Transform& weapon,const rock::api::Transform& palmInWeapon,const Point& head,const Point& offset) noexcept {
    if(!validTransform(weapon)||!validTransform(palmInWeapon))return {};
    for(const auto value:offset)if(!std::isfinite(value))return {};
    auto marker=transformPoint(weapon,{palmInWeapon.translate[0],palmInWeapon.translate[1],palmInWeapon.translate[2]});
    // Weapon geometry is +Y muzzle-forward, +X right, +Z up. The firing palm
    // supplies only the position: its authored wrist tilt must never rotate
    // the left-side display, its offset axes, or its inspection visibility gate.
    const Point side{-weapon.rotate[0],-weapon.rotate[1],-weapon.rotate[2]},weaponUp{weapon.rotate[6],weapon.rotate[7],weapon.rotate[8]};
    const auto normalize=[](Point& p){const auto length=std::hypot(p[0],p[1],p[2]);if(!std::isfinite(length)||length<.0001f)return false;for(auto& v:p)v/=length;return true;};
    const auto cross=[](const Point& a,const Point& b)->Point{return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};};
    auto right=cross(weaponUp,side);if(!normalize(right))return {};auto up=cross(side,right);if(!normalize(up))return {};
    // Translate in the panel's weapon-fixed axes, never world/head axes.
    for(int i=0;i<3;++i)marker[i]+=right[i]*offset[0]+up[i]*offset[1]+side[i]*offset[2];
    Point toHead;for(int i=0;i<3;++i)toHead[i]=head[i]-marker[i];if(!normalize(toHead))return {};
    WeaponHudPose out;out.valid=true;
    std::copy(marker.begin(),marker.end(),out.pose.center);std::copy(right.begin(),right.end(),out.pose.right);
    std::copy(up.begin(),up.end(),out.pose.up);std::copy(side.begin(),side.end(),out.pose.front);
    out.pose.physicalWidth=4.5f;out.pose.physicalHeight=4.5f*480.f/1024.f;
    const float facing=side[0]*toHead[0]+side[1]*toHead[1]+side[2]*toHead[2];
    out.opacity=.55f*std::clamp((facing-.5f)/(.70710678f-.5f),0.f,1.f);return out;
}
}
