#include "Admission.h"
#include "SlideMotion.h"
#include <nlohmann/json.hpp>
#include <cassert>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>

using namespace rock::api;
int main(int argc,char** argv) {
    assert(argc==2);const auto pack=diamond::loadSlidePack(argv[1]);
    assert(pack.variants.size()==196);
    diamond::ResolvedSlidePack resolved;resolved.weapon=0x1c000f9b;
    for(const auto& slot:pack.slots){std::vector<std::uint32_t> records;for(const auto& key:slot.records)records.push_back(0x1c000000|key.localId);resolved.slots.push_back(records);}
    for(const auto& v:pack.variants)resolved.variants.push_back({0x1c000000|v.receiver.localId,0x1c000000|v.magazine.localId});
    // The game's HKX hierarchy uses Weapon, not the owner-relative WEAPON
    // receiver root or Mag magazine root emitted by the old simulation export.
    std::vector<weaponparts::SourceV1> sources;
    const auto node=[&](const char* name,std::uint64_t parent,std::uint32_t body=0x7fffffff){
        weaponparts::SourceV1 source;source.sourceKey=sources.size()+1;source.parentKey=parent;
        source.weaponGenerationKey=123;source.bodyId=body;std::strcpy(source.name,name);sources.push_back(source);
    };
    node("Weapon",0);node("WeaponBolt",1);node("WeaponExtra1",1);node("WeaponExtra2",1);node("WeaponMagazine",1);
    node("WeaponMagazineChild1",5);node("WeaponMagazineChild2",5);node("WeaponMagazineChild3",5);node("WeaponMagazineChild4",5);node("WeaponMagazineChild5",5);
    node("Slide:0",2,50);node("P-Glock19xSights",2);node("Sight:0",12,51);node("Barrel:0",3,52);
    for(std::size_t n=0;n<pack.variants.size();++n) {
        const auto& v=pack.variants[n];const auto& p=v.profile;
        std::vector<weapon::WeaponCompositionEntryV1> entries;
        for(const auto& mod:p.mods){weapon::WeaponCompositionEntryV1 e;e.omodFormId=0x1c000000|mod.localId;e.flags=1;entries.push_back(e);}
        weapon::WeaponCompositionStateV1 state;state.weaponFormId=resolved.weapon;state.weaponGenerationKey=123;state.entryCount=static_cast<std::uint32_t>(entries.size());
        assert(diamond::selectSlideVariant(resolved,state,entries)==static_cast<int>(n));
        const auto binding=diamond::bindSlideSources(p,123,sources);
        assert(binding.status==diamond::SourceBindingStatus::Ready&&binding.anchor==1&&binding.count==2);
        assert(binding.targets[0].bodyId==50&&binding.targets[1].bodyId==51); // Never grabs the barrel collider.
        for(const auto& target:std::span(binding.targets).first(binding.count))assert(target.grabMode==weaponparts::WeaponPartGrabModeV1::AttachOnly&&target.groupId==1&&target.flags==258);
        for(const auto index:p.slideTracks)assert(binding.tracks[index]!=0);
        auto rejected=sources;rejected[1].parentKey=3;
        assert(diamond::bindSlideSources(p,123,rejected).status!=diamond::SourceBindingStatus::Ready);
        rejected=sources;rejected.push_back(sources[1]);rejected.back().sourceKey=999;
        assert(diamond::bindSlideSources(p,123,rejected).status==diamond::SourceBindingStatus::MissingPart);
        rejected=sources;rejected[10].bodyId=rejected[12].bodyId=0x7fffffff;
        assert(diamond::bindSlideSources(p,123,rejected).status==diamond::SourceBindingStatus::NoColliders);
        assert(diamond::bindSlideSources(p,124,sources).status==diamond::SourceBindingStatus::MissingFrame);
        entries[0].omodFormId=0x1cffffff;assert(diamond::selectSlideVariant(resolved,state,entries)==-1);
        // Every captured key and half-key controls the projection, including
        // the short QuickHands strokes and the drum's different follower set.
        diamond::SlideMotion motion;const diamond::Point contact{1,.3f,.4f};
        const auto point=[&](float value){return diamond::transformPoint(diamond::transform(diamond::sampleSlide(p,p.slideTrack,value)),contact);};
        motion.begin(p,point(0));
        for(unsigned i=0;i<=2*(p.frames-1);++i){const float progress=float(i)/float(2*(p.frames-1));motion.pull(point(progress));assert(std::abs(motion.progress()-progress)<.002f);}
        motion.release();motion.tick(.25f);assert(!motion.active());
    }
    std::ifstream input(argv[1]);nlohmann::json document;input>>document;
    const auto rejects=[&](auto edit){auto bad=document;edit(bad);bool rejected=false;try{(void)diamond::parseSlidePack(bad.dump());}catch(...){rejected=true;}assert(rejected);};
    rejects([](auto& p){p["profiles"].erase(0);});
    rejects([](auto& p){p["profiles"][1]=p["profiles"][0];});
    rejects([](auto& p){p["profiles"][0]["tracks"][0]["runtimePath"]="WEAPON/WeaponBolt";});
    rejects([](auto& p){p["profiles"][0]["tracks"][0]["poses"].erase(0);});
    rejects([](auto& p){p["profiles"][0]["receiver"]="Glock19x.esp:ffffff";});
    std::cout<<"PASS: all 196 source profiles, native rig paths, collider targets, ambiguity/generation rejection and complete strokes\n";
}
