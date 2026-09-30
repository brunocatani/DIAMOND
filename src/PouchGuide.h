#pragma once
#include "AmmoPouch.h"
#include <ROCK/Diagnostics.h>
#include <RPSUIFrameworkApi.h>
#include <optional>

namespace diamond {
enum class PouchHint : unsigned {Outside,Ready,Busy,Unavailable,Paused};
inline const char* pouchHintText(PouchHint hint) noexcept {
    switch(hint) {
    case PouchHint::Ready:return "GRAB MAGAZINE";
    case PouchHint::Busy:return "Free your left hand";
    case PouchHint::Unavailable:return "No magazine available";
    case PouchHint::Paused:return "Adjusting pouch";
    default:return "Reach into the outline";
    }
}
// The guide uses the very same local box and world transform as insidePouch.
inline std::array<rock::api::diagnostics::DebugOverlayLineV1,12> pouchBoundary(
    const PouchConfig& config,const rock::api::Transform& world,PouchHint hint) noexcept {
    std::array<Point,8> corners{};
    for(unsigned i=0;i<8;++i) {
        Point p=config.grabCenter;
        for(unsigned axis=0;axis<3;++axis)p[axis]+=config.grabHalfExtents[axis]*((i&(1u<<axis))?1.f:-1.f);
        corners[i]=transformPoint(world,p);
    }
    const std::array<float,4> color=hint==PouchHint::Ready?std::array{.15f,1.f,.65f,.95f}:
        hint==PouchHint::Busy?std::array{1.f,.6f,.15f,.9f}:std::array{.25f,.7f,.85f,.65f};
    std::array<rock::api::diagnostics::DebugOverlayLineV1,12> lines{};unsigned n=0;
    for(unsigned i=0;i<8;++i)for(unsigned axis=0;axis<3;++axis)if(!(i&(1u<<axis))) {
        auto& line=lines[n++];std::copy(corners[i].begin(),corners[i].end(),line.startGame);
        const auto& end=corners[i|(1u<<axis)];std::copy(end.begin(),end.end(),line.endGame);
        std::copy(color.begin(),color.end(),line.color);
    }
    return lines;
}
inline std::optional<rpsui::sdk::PanelPoseV1> pouchHintPose(const PouchConfig& config,const rock::api::Transform& world,const Point& viewer) noexcept {
    rpsui::sdk::PanelPoseV1 pose;
    auto center=config.grabCenter;center[1]+=config.grabHalfExtents[1]+3.f;center[2]+=config.grabHalfExtents[2]+.5f;
    const auto position=transformPoint(world,center);std::copy(position.begin(),position.end(),pose.center);
    const auto normalize=[](Point& v){const auto length=std::hypot(v[0],v[1],v[2]);if(!std::isfinite(length)||length<.0001f)return false;for(auto& x:v)x/=length;return true;};
    const auto cross=[](const Point& a,const Point& b)->Point{return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};};
    Point front;for(int i=0;i<3;++i)front[i]=viewer[i]-position[i];if(!normalize(front))return {};
    // Keep the label anchored to the pouch while making it readable from the
    // headset above/behind the bag, including when its configured rotation flips.
    const Point upHint=std::abs(front[2])>.98f?Point{0,1,0}:Point{0,0,1};
    auto right=cross(upHint,front);if(!normalize(right))return {};const auto up=cross(front,right);
    std::copy(right.begin(),right.end(),pose.right);std::copy(up.begin(),up.end(),pose.up);std::copy(front.begin(),front.end(),pose.front);
    pose.physicalWidth=18.f*world.scale;pose.physicalHeight=4.5f*world.scale;return pose;
}
}
