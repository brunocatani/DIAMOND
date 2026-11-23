#pragma once
#include "Settings.h"
#include <RPS_UI_Framework/Framework.h>
#include <RPS_UI_Framework/WorldDraw.h>
#include <optional>

namespace diamond {
enum class PouchHint : unsigned {Outside,Ready,Busy,Unavailable,Paused};
inline const char* pouchHintText(PouchHint hint) noexcept {
    switch(hint) {
    case PouchHint::Ready:return "GRAB MAGAZINE";
    case PouchHint::Busy:return "Free your hand";
    case PouchHint::Unavailable:return "No magazine left";
    case PouchHint::Paused:return "Adjusting pouch";
    default:return "Hold grab and reach in";
    }
}
// Whether a pouch part shows for where the drawing hand is.
inline bool pouchPartShows(Visibility visibility,bool inside,bool nearby) noexcept {
    return visibility==Visibility::Always||(visibility==Visibility::Near&&(nearby||inside))||(visibility==Visibility::Inside&&inside);
}
// Green when a magazine is ready, amber while the hand is busy, red when none is left.
inline std::optional<Rgb> pouchStatusColor(PouchHint hint) noexcept {
    switch(hint) {
    case PouchHint::Ready:return Rgb{.15f,1.f,.65f};
    case PouchHint::Busy:return Rgb{1.f,.6f,.15f};
    case PouchHint::Unavailable:return Rgb{1.f,.3f,.25f};
    default:return std::nullopt;
    }
}
// The guide uses the very same local box and world transform as insidePouch.
inline std::array<rpsui::api::world_draw::Line,12> pouchBoundary(
    const PouchConfig& config,const rock::api::Transform& world,PouchHint hint) noexcept {
    std::array<Point,8> corners{};
    for(unsigned i=0;i<8;++i) {
        Point p=config.grabCenter;
        for(unsigned axis=0;axis<3;++axis)p[axis]+=config.grabHalfExtents[axis]*((i&(1u<<axis))?1.f:-1.f);
        corners[i]=transformPoint(world,p);
    }
    // Theme colours exist only in RPS UI's render callback; Theme draws the outline cyan.
    const auto status=config.statusColors?pouchStatusColor(hint):std::nullopt;
    const auto rgb=status?*status:config.indicatorColor?paletteColor(config.indicatorColor-1):paletteColor(3);
    const std::array<float,4> color{rgb[0],rgb[1],rgb[2],status?.95f:.65f};
    std::array<rpsui::api::world_draw::Line,12> lines{};unsigned n=0;
    for(unsigned i=0;i<8;++i)for(unsigned axis=0;axis<3;++axis)if(!(i&(1u<<axis))) {
        auto& line=lines[n++];std::copy(corners[i].begin(),corners[i].end(),line.start);
        const auto& end=corners[i|(1u<<axis)];std::copy(end.begin(),end.end(),line.end);
        std::copy(color.begin(),color.end(),line.color);
    }
    return lines;
}
inline std::optional<rpsui::api::framework::PanelPose> pouchHintPose(const PouchConfig& config,const rock::api::Transform& world,const Point& viewer) noexcept {
    if(!validTransform(world)||!validTransform(config.indicatorRotation))return {};
    // Start at the actual pickup center. A viewer-facing outward offset keeps
    // the panel away from the body even when the pouch has been rotated.
    auto base=world;base.scale=1;
    const auto anchor=transformPoint(world,config.grabCenter);std::copy(anchor.begin(),anchor.end(),base.translate);
    const auto normalize=[](Point& v){const auto length=std::hypot(v[0],v[1],v[2]);if(!std::isfinite(length)||length<.0001f)return false;for(auto& x:v)x/=length;return true;};
    const auto cross=[](const Point& a,const Point& b)->Point{return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};};
    const auto faceViewer=[&]{
        Point front;for(int i=0;i<3;++i)front[i]=viewer[i]-base.translate[i];if(!normalize(front))return false;
        const Point upHint=std::abs(front[2])>.98f?Point{0,1,0}:Point{0,0,1};
        auto right=cross(upHint,front);if(!normalize(right))return false;const auto up=cross(front,right);
        std::copy(right.begin(),right.end(),base.rotate);std::copy(up.begin(),up.end(),base.rotate+3);std::copy(front.begin(),front.end(),base.rotate+6);return true;
    };
    if(config.indicatorFacePlayer&&!faceViewer())return {};
    // Position uses the neutral panel axes, before its manual tilt/turn/roll.
    // Offsets are game units, independent of the pouch's mesh scale.
    const auto position=transformPoint(base,config.indicatorOffset);std::copy(position.begin(),position.end(),base.translate);
    if(config.indicatorFacePlayer&&!faceViewer())return {};
    const auto oriented=compose(base,config.indicatorRotation);
    rpsui::api::framework::PanelPose pose;std::copy(position.begin(),position.end(),pose.center);
    std::copy_n(oriented.rotate,3,pose.right);std::copy_n(oriented.rotate+3,3,pose.up);std::copy_n(oriented.rotate+6,3,pose.front);
    pose.physicalWidth=18.f*world.scale*config.indicatorSize;pose.physicalHeight=4.5f*world.scale*config.indicatorSize;return pose;
}
}
