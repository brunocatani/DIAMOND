#pragma once
#include "Settings.h"
#include <RPS_UI_Framework/NumberOverlay.h>
#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>

namespace diamond {
// What one magazine holds. ammoForm is 0 when no weapon has loaded it yet.
struct MagazineReadout {std::uint32_t rounds{},capacity{},ammoForm{};};

// The caliber an ammunition's name gives, for a counter label: "10mm Round"
// becomes "10mm"; a name longer than capacity keeps its whole leading words.
inline std::string caliberText(std::string_view name,std::size_t capacity=31) {
    const auto space=[](char c){return c==' '||c=='\t'||c=='\r'||c=='\n';};
    const auto trim=[&](std::string_view value){
        while(!value.empty()&&space(value.front()))value.remove_prefix(1);
        while(!value.empty()&&space(value.back()))value.remove_suffix(1);
        return value;
    };
    const auto lower=[](char c){return c>='A'&&c<='Z'?static_cast<char>(c+32):c;};
    name=trim(name);
    for(const std::string_view word:{std::string_view{"rounds"},std::string_view{"round"},std::string_view{"ammo"}}) {
        if(name.size()<=word.size()+1||!space(name[name.size()-word.size()-1]))continue;
        const auto tail=name.substr(name.size()-word.size());
        if(std::equal(tail.begin(),tail.end(),word.begin(),[&](char a,char b){return lower(a)==b;})){name=trim(name.substr(0,name.size()-word.size()));break;}
    }
    if(name.size()>capacity) {
        const auto cut=name.substr(0,capacity+1).find_last_of(" \t");
        name=cut==std::string_view::npos||cut==0?name.substr(0,capacity):trim(name.substr(0,cut));
    }
    return std::string(name);
}
// The text beside the number: "/30" for Plain with its capacity, then the caliber.
inline std::string magazineLabel(const MagazineCounterConfig& config,const MagazineReadout& readout,std::string_view caliber) {
    std::string label;
    if(config.style==configuration::CounterStyle::Plain&&config.capacity&&readout.capacity)label="/"+std::to_string(readout.capacity);
    if(config.caliber&&!caliber.empty()){if(!label.empty())label+=' ';label+=caliber;}
    return label;
}
// Above the magazine's bounds, facing the viewer, at kAspect.
inline std::optional<rpsui::api::framework::PanelPose> magazineCounterPose(const Point& center,float radius,const Point& viewer,float width,float height) noexcept {
    if(!std::isfinite(radius)||radius<0||!std::isfinite(width)||width<=0||!std::isfinite(height))return {};
    Point marker=center;marker[2]+=radius+height;
    Point front;float length{};for(int i=0;i<3;++i){front[i]=viewer[i]-marker[i];length+=front[i]*front[i];}
    length=std::sqrt(length);if(!std::isfinite(length)||length<.001f)return {};for(auto& v:front)v/=length;
    Point right{-front[1],front[0],0};const auto horizontal=std::hypot(right[0],right[1]);
    if(horizontal<.001f)right={1,0,0};else for(auto& v:right)v/=horizontal;
    const Point up{front[1]*right[2]-front[2]*right[1],front[2]*right[0]-front[0]*right[2],front[0]*right[1]-front[1]*right[0]};
    rpsui::api::framework::PanelPose pose;
    std::copy(marker.begin(),marker.end(),pose.center);std::copy(front.begin(),front.end(),pose.front);
    std::copy(right.begin(),right.end(),pose.right);std::copy(up.begin(),up.end(),pose.up);
    pose.physicalWidth=width;pose.physicalHeight=width/rpsui::api::number_overlay::kAspect;return pose;
}

// One RPS UI number overlay per hand (0 right, 1 left), drawn by the host.
// Frame owner only; RPS UI copies each presentation.
class MagazineCounter {
public:
    void connect() noexcept;
    // True when the overlay shows, or the settings leave it closed on purpose.
    bool present(unsigned hand,const MagazineCounterConfig&,const MagazineReadout&,const Point& center,float radius,const Point& viewer);
    void hide(unsigned hand) noexcept;
private:
    struct Overlay {std::uint64_t handle{},sequence{};bool open{};std::uint32_t ammoForm{};std::string caliber;};
    bool bind();
    void report(const char* stage,rpsui::api::Result) noexcept;
    const rpsui::api::framework::Api* ui_{};
    const rpsui::api::number_overlay::Api* numbers_{};
    std::uint64_t owner_{};
    std::array<Overlay,2> overlays_{};
    rpsui::api::Result reported_{rpsui::api::Result::Ok};
};
}
