#pragma once
#include "SlideMotion.h"
#include "AmmoState.h"
#include <RPS_UI_Framework/Framework.h>
#include <algorithm>
#include <cmath>

namespace diamond {
struct WeaponHudPose {rpsui::api::framework::PanelPose pose;float opacity{};bool valid{};};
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
}
