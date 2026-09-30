#include "SlideMotion.h"
#include <algorithm>
#include <cmath>
#include <limits>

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
void SlideMotion::begin(const Profile& profile,const Point& hand) {
    handStart_=hand;held_=true;overpulled_=false;
    manual_=profile.mechanism==Mechanism::ManualBolt;
    if(manual_){axis_=profile.inputAxis;travel_=profile.inputTravel;manualDuration_=profile.duration;startProgress_=progress_;return;}
    const auto current=transform(sampleSlide(profile,profile.slideTrack,progress_));
    const auto contact=transformPoint(inverse(current),hand);
    // Just as in Reload Maker, project the physical grab point onto the source
    // motion curve. This preserves nonlinear travel and prevents a grab snap.
    keyCount_=static_cast<std::size_t>(std::abs(static_cast<int>(profile.closedFrame)-static_cast<int>(profile.openFrame)))+1;
    for(std::size_t i=0;i<keyCount_;++i){const auto p=float(i)/float(keyCount_-1);curve_[i]={transformPoint(transform(sampleSlide(profile,profile.slideTrack,p)),contact),p};}
    curveStart_=transformPoint(current,contact);
}
void SlideMotion::pull(const Point& hand) noexcept {
    if(!held_)return;
    if(manual_) {
        float movement=0;for(int i=0;i<3;++i){if(!std::isfinite(hand[i]))return;movement+=(hand[i]-handStart_[i])*axis_[i];}
        // Manual bolts have two resting positions. Crossing halfway commits
        // the full stroke; releasing never springs an open bolt closed. Keep
        // the grab origin fixed so sub-threshold input can accumulate.
        manualTarget_=startProgress_+movement/travel_>.5f?1.f:0.f;
        return;
    }
    Point desired{};for(int i=0;i<3;++i){if(!std::isfinite(hand[i]))return;desired[i]=curveStart_[i]+hand[i]-handStart_[i];}
    if(keyCount_>1) {
        const auto& end=curve_[keyCount_-1].point;const auto& start=curve_[0].point;
        float beyond=0,length=0;
        for(int i=0;i<3;++i){const auto axis=end[i]-start[i];beyond+=(desired[i]-end[i])*axis;length+=axis*axis;}
        // A catch-held slide is already at the last sampled pose. A deliberate
        // extra pull releases it without inventing another barrel/slide pose.
        overpulled_=overpulled_||(length>1e-8f&&beyond>=length*.05f);
    }
    float best=std::numeric_limits<float>::max(),progress=progress_;
    for(std::size_t i=1;i<keyCount_;++i){
        const auto& a=curve_[i-1];const auto& b=curve_[i];
        Point delta{};float length=0,projection=0;
        for(int k=0;k<3;++k){delta[k]=b.point[k]-a.point[k];length+=delta[k]*delta[k];projection+=(desired[k]-a.point[k])*delta[k];}
        if(length<1e-12f)continue;
        const auto u=std::clamp(projection/length,0.f,1.f);float distance=0;
        for(int k=0;k<3;++k){const auto d=desired[k]-a.point[k]-u*delta[k];distance+=d*d;}
        if(distance<best){best=distance;progress=a.progress+u*(b.progress-a.progress);}
    }
    progress_=progress;peak_=std::max(peak_,progress_);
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
    if(!manual_&&!held_&&std::isfinite(seconds)&&seconds>0)progress_=std::max(0.f,progress_-seconds*4.f);
}
}
