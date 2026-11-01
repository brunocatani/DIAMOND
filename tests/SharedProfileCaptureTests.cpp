#include "Profile.h"
#include "Admission.h"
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
    if(argc==5&&std::string_view(argv[1])=="--configured") {
        const auto a=diamond::loadSlidePack(argv[2]),b=diamond::loadSlidePack(argv[3]),combined=diamond::loadSlidePack(argv[4]);
        assert(combined.variants.size()==a.variants.size()+b.variants.size());
        std::size_t index=0;
        for(const auto* source:{&a,&b})for(const auto& v:source->variants) {
            const auto& result=combined.variants[index++];
            assert(result.receiver==v.receiver&&result.magazine==v.magazine&&result.operatingPart==v.operatingPart);
            assert(result.profile.mechanism==v.profile.mechanism&&result.profile.tracks.size()==v.profile.tracks.size());
            same(result.profile.fireCycle,v.profile.fireCycle);
            for(std::size_t t=0;t<v.profile.tracks.size();++t) {
                const auto& x=v.profile.tracks[t];const auto& y=result.profile.tracks[t];
                assert(x.runtimePath==y.runtimePath&&x.record==y.record&&x.model==y.model);
                same(x.poses,y.poses);same(x.opening,y.opening);same(x.closing,y.closing);same(x.firePoses,y.firePoses);
                for(float u:{0.f,.25f,.5f,.75f,1.f})for(bool closing:{false,true})
                    same(diamond::sampleMechanism(v.profile,unsigned(t),u,closing,false),diamond::sampleMechanism(result.profile,unsigned(t),u,closing,false));
            }
        }
        assert(a.variants.front().profile.mechanism!=b.variants.front().profile.mechanism);
        // Replay the actual captured selectors through admission, including
        // groups with and without an independent operating-part selector.
        std::map<std::string,std::uint32_t> plugins;
        const auto resolve=[&](const diamond::FormKey& key) {
            if(!key.localId)return std::uint32_t{};
            const auto [it,inserted]=plugins.try_emplace(key.plugin,std::uint32_t(plugins.size()+1)<<24);
            return it->second|key.localId;
        };
        diamond::ResolvedSlidePack forms;forms.weapon=resolve(combined.weapon);
        forms.standardReceiver=resolve(combined.standardReceiver);forms.magazineAttachPoint=resolve(combined.magazineAttachPoint);
        for(const auto& key:combined.embeddedMagazineReceivers)forms.embeddedMagazineReceivers.push_back(resolve(key));
        for(const auto& v:combined.variants) {
            diamond::ResolvedSlidePack::Variant value{resolve(v.receiver),resolve(v.magazine),resolve(v.operatingPart),resolve(v.profile.operatingAttachPoint),bool(v.operatingPart.localId)};
            forms.selectorIndex.emplace(std::make_tuple(value.receiver,value.magazine,value.operatingPart),forms.variants.size());
            forms.variants.push_back(value);
        }
        for(std::size_t i=0;i<forms.variants.size();++i) {
            const auto& v=forms.variants[i];
            std::vector<rock::api::weapon::WeaponCompositionEntryV1> entries;
            for(const auto [id,point]:{std::pair(v.receiver,std::uint32_t{}),std::pair(v.magazine,forms.magazineAttachPoint),std::pair(v.operatingPart,v.operatingAttachPoint)}) {
                if(!id)continue;
                rock::api::weapon::WeaponCompositionEntryV1 entry{};entry.omodFormId=id;entry.attachPointFormId=point;
                entry.flags=std::uint32_t(rock::api::weapon::WeaponCompositionFlagV1::Active)|(point?std::uint32_t(rock::api::weapon::WeaponCompositionFlagV1::AttachPointResolved):0);
                entries.push_back(entry);
            }
            rock::api::weapon::WeaponCompositionStateV1 state{};state.weaponFormId=forms.weapon;state.weaponGenerationKey=1;state.entryCount=std::uint32_t(entries.size());
            assert(diamond::selectSlideVariant(forms,state,entries)==static_cast<int>(i));
        }
        std::cout<<"Configured capture groups retain independent mechanisms, selectors, bindings and samples: "<<index<<" variants\n";
        return 0;
    }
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
