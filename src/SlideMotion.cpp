#include "SlideMotion.h"
#include <algorithm>
#include <cmath>

namespace diamond {
rock::api::Transform transform(const Pose& p) noexcept {
    const auto x=p.quaternion[0],y=p.quaternion[1],z=p.quaternion[2],w=p.quaternion[3];
    return {{1-2*(y*y+z*z),2*(x*y+z*w),2*(x*z-y*w),
        2*(x*y-z*w),1-2*(x*x+z*z),2*(y*z+x*w),
        2*(x*z+y*w),2*(y*z-x*w),1-2*(x*x+y*y)},
        {p.position[0],p.position[1],p.position[2]},p.scale};
}
Point transformPoint(const rock::api::Transform& t,const Point& p) noexcept {
    Point result{};
    for(int c=0;c<3;++c){double sum=t.translate[c];for(int r=0;r<3;++r)sum+=double(t.rotate[r*3+c])*p[r]*t.scale;result[c]=static_cast<float>(sum);}
    return result;
}
rock::api::Transform compose(const rock::api::Transform& p,const rock::api::Transform& c) noexcept {
    rock::api::Transform result;
    for(int r=0;r<3;++r)for(int col=0;col<3;++col){double sum=0;for(int k=0;k<3;++k)sum+=double(c.rotate[r*3+k])*p.rotate[k*3+col];result.rotate[r*3+col]=static_cast<float>(sum);}
    const auto position=transformPoint(p,{c.translate[0],c.translate[1],c.translate[2]});
    std::copy(position.begin(),position.end(),result.translate);result.scale=p.scale*c.scale;return result;
}
rock::api::Transform inverse(const rock::api::Transform& t) noexcept {
    rock::api::Transform result;
    result.scale=1/t.scale;
    for(int r=0;r<3;++r)for(int c=0;c<3;++c)result.rotate[r*3+c]=t.rotate[c*3+r];
    for(int r=0;r<3;++r){double sum=0;for(int c=0;c<3;++c)sum-=double(t.rotate[r*3+c])*t.translate[c]/t.scale;result.translate[r]=static_cast<float>(sum);}
    return result;
}
bool validTransform(const rock::api::Transform& t) noexcept {
    if(!std::isfinite(t.scale)||t.scale<.0001f)return false;
    for(auto v:t.rotate)if(!std::isfinite(v))return false;
    for(auto v:t.translate)if(!std::isfinite(v))return false;
    for(int r=0;r<3;++r)for(int s=0;s<3;++s){float dot=0;for(int c=0;c<3;++c)dot+=t.rotate[r*3+c]*t.rotate[s*3+c];if(std::abs(dot-(r==s?1.f:0.f))>.01f)return false;}
    return true;
}
bool SlideMotion::begin(const Profile& profile,const Point& hand) {
    handStart_=hand;held_=true;overpulled_=displaced_=false;startProgress_=progress_;
    stays_=openingFeedAccess(profile.mechanism);
    if(stays_)closing_=false;
    manual_=profile.mechanism==Mechanism::ManualBolt;
    if(manual_){axis_=profile.inputAxis;travel_=profile.inputTravel;manualDuration_=profile.duration;return true;}
    const auto current=transform(sampleSlide(profile,profile.slideTrack,progress_));
    // Calibrate rotary-only guides from the primary authored surface point,
    // not the player's wrist offset. Either hand gets the same gesture.
    const auto contact=profile.grabPoints&&!profile.grabPoints->empty()?profile.grabPoints->front().position:
        transformPoint(inverse(current),hand);
    // Ordinary charging handles own their input travel. Deployed handles keep
    // their bolt-distance mapping so unfolding never lengthens the gesture.
    // Regrab starts at current progress without snapping.
    const bool handleInput=profile.mechanism==Mechanism::ChargingHandle&&profile.tracks[profile.slideTrack].grabPoses.empty();
    const auto track=profile.mechanism==Mechanism::Pistol||handleInput?profile.slideTrack:profile.boltTrack;
    const auto closed=sampleSlide(profile,track,0),open=sampleSlide(profile,track,1);
    float squared=0;
    for(int i=0;i<3;++i){axis_[i]=open.position[i]-closed.position[i];squared+=axis_[i]*axis_[i];}
    if(stays_||squared<.0001f) {
        // A cell lever can have an offset animation origin. Its actual contact
        // chord owns the gesture, not that origin's unrelated orbit.
        const auto a=transformPoint(transform(sampleSlide(profile,profile.slideTrack,0)),contact);
        const auto b=transformPoint(transform(sampleSlide(profile,profile.slideTrack,1)),contact);
        squared=0;for(int i=0;i<3;++i){axis_[i]=b[i]-a[i];squared+=axis_[i]*axis_[i];}
    }
    travel_=std::sqrt(squared);
    if(!std::isfinite(travel_)||travel_<.01f){held_=false;return false;}
    for(auto& v:axis_)v/=travel_;
    return true;
}
void SlideMotion::pull(const Point& hand) noexcept {
    if(!held_)return;
    float movement=0;for(int i=0;i<3;++i){if(!std::isfinite(hand[i]))return;movement+=(hand[i]-handStart_[i])*axis_[i];}
    float displacement2=0;for(int i=0;i<3;++i){const float d=hand[i]-handStart_[i];displacement2+=d*d;}
    displaced_=displaced_||displacement2>=travel_*travel_*.0025f;
    const float requested=startProgress_+movement/travel_;
    if(manual_) {
        // Manual bolts have two resting positions. Crossing halfway commits
        // the full stroke; releasing never springs an open bolt closed. Keep
        // the grab origin fixed so sub-threshold input can accumulate.
        manualTarget_=requested>.5f?1.f:0.f;
        return;
    }
    overpulled_=overpulled_||requested>=1.05f;
    progress_=std::clamp(requested,0.f,1.f);peak_=std::max(peak_,progress_);
}
void SlideMotion::tick(float seconds) noexcept {
    if(manual_&&std::isfinite(seconds)&&seconds>0) {
        if(manualTarget_!=progress_) {
            closing_=manualTarget_<progress_;
            const float step=seconds/std::max(manualDuration_,.001f);
            progress_=closing_?std::max(manualTarget_,progress_-step):std::min(manualTarget_,progress_+step);
            peak_=std::max(peak_,progress_);
        }
        return;
    }
    // Reload Maker WeaponSimulation::tick returns at four strokes/second.
    if(!manual_&&(!stays_||closing_)&&!held_&&std::isfinite(seconds)&&seconds>0)progress_=std::max(0.f,progress_-seconds*4.f);
}
}
