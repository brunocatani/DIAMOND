#include "Profile.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <set>

namespace {
void same(const diamond::Pose& a,const diamond::Pose& b) {
    assert(a.position==b.position&&a.quaternion==b.quaternion&&a.scale==b.scale);
}
void same(const diamond::SharedCurve<diamond::Pose>& a,const diamond::SharedCurve<diamond::Pose>& b) {
    assert(a.size()==b.size());for(std::size_t i=0;i<a.size();++i)same(a[i],b[i]);
}
}
int main(int argc,char** argv) {
    if(argc!=3)return 2;
    const auto start=std::chrono::steady_clock::now();
    auto original=diamond::loadSlidePack(argv[1]);
    const auto middle=std::chrono::steady_clock::now();
    auto compact=diamond::loadSlidePack(argv[2]);
    const auto end=std::chrono::steady_clock::now();
    assert(original.weapon==compact.weapon&&original.variants.size()==compact.variants.size());
    std::set<const diamond::Pose*> storage;
    std::size_t references=0;
    for(std::size_t i=0;i<original.variants.size();++i) {
        const auto& old=original.variants[i];const auto& now=compact.variants[i];
        assert(old.receiver==now.receiver&&old.magazine==now.magazine&&old.operatingPart==now.operatingPart);
        const auto& a=old.profile;const auto& b=now.profile;
        assert(a.mechanism==b.mechanism&&a.tracks.size()==b.tracks.size()&&a.slideTracks==b.slideTracks);
        assert(a.inputAxis==b.inputAxis&&a.inputTravel==b.inputTravel&&a.openingProgress==b.openingProgress&&a.closingProgress==b.closingProgress);
        same(a.fireCycle,b.fireCycle);
        for(std::size_t hand=0;hand<2;++hand) {
            assert(a.operatingFingers[hand].hand==b.operatingFingers[hand].hand);
            if(a.operatingFingers[hand].hand==rock::api::Hand::None)continue;
            for(std::size_t joint=0;joint<15;++joint) {
                const auto& x=a.operatingFingers[hand].joints[joint];const auto& y=b.operatingFingers[hand].joints[joint];
                assert(x.scale==y.scale);
                for(int k=0;k<3;++k)assert(x.translate[k]==y.translate[k]);
                for(int k=0;k<9;++k)assert(x.rotate[k]==y.rotate[k]);
            }
        }
        for(std::size_t t=0;t<a.tracks.size();++t) {
            const auto& x=a.tracks[t];const auto& y=b.tracks[t];
            assert(x.record==y.record&&x.model==y.model&&x.path==y.path&&x.runtimePath==y.runtimePath&&x.name==y.name);
            same(x.poses,y.poses);same(x.opening,y.opening);same(x.closing,y.closing);same(x.firePoses,y.firePoses);same(x.grabPoses,y.grabPoses);
            if(!y.poses.empty()){storage.insert(y.poses.data());++references;}
            for(float u:{0.f,.125f,.25f,.5f,.75f,.875f,1.f})for(bool closing:{false,true})
                same(diamond::sampleMechanism(a,unsigned(t),u,closing,false),diamond::sampleMechanism(b,unsigned(t),u,closing,false));
        }
    }
    std::cout<<"Equivalent variants="<<compact.variants.size()<<" curveReferences="<<references<<" uniqueCurveStorage="<<storage.size()
        <<" originalMs="<<std::chrono::duration_cast<std::chrono::milliseconds>(middle-start).count()
        <<" sharedMs="<<std::chrono::duration_cast<std::chrono::milliseconds>(end-middle).count()<<'\n';
}
