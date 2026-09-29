#include "Admission.h"
#include "SlideMotion.h"
#include <nlohmann/json.hpp>
#include <cassert>
#include <cstring>
#include <fstream>
#include <iostream>
#include <set>

using namespace rock::api;
int main(int argc,char** argv) {
    assert(argc==3);const auto pack=diamond::loadSlidePack(argv[1]);
    assert(pack.variants.size()==196);
    diamond::ResolvedSlidePack resolved;resolved.weapon=0x1c000f9b;
    for(const auto& slot:pack.slots){std::vector<std::uint32_t> records;for(const auto& key:slot.records)records.push_back(0x1c000000|key.localId);resolved.slots.push_back(records);}
    for(const auto& v:pack.variants)resolved.variants.push_back({0x1c000000|v.receiver.localId,0x1c000000|v.magazine.localId});
    std::ifstream evidence(argv[2]);nlohmann::json captured;evidence>>captured;
    assert(captured["snapshots"].size()==2);
    for(const auto& snapshot:captured["snapshots"]) {
        // Exact source keys, parents, names and body IDs from the failed 20:45
        // session. Both initial equip and re-equip have the native wrappers.
        std::vector<weaponparts::SourceV1> sources;
        for(const auto& entry:snapshot) {
            weaponparts::SourceV1 source;source.sourceKey=entry["key"];source.parentKey=entry["parent"];source.bodyId=entry["body"];source.weaponGenerationKey=123;
            const auto name=entry["name"].get<std::string>();assert(name.size()<sizeof(source.name));std::strcpy(source.name,name.c_str());sources.push_back(source);
        }
        const auto indexOf=[&](const char* name){const auto found=std::find_if(sources.begin(),sources.end(),[&](const auto& s){return std::strcmp(s.name,name)==0;});assert(found!=sources.end());return static_cast<std::size_t>(found-sources.begin());};
        const auto bolt=indexOf("WeaponBolt"),barrel=indexOf("WeaponExtra1"),mount=indexOf("P-Receiver"),instance=indexOf("Weapon  (1C000F9B)"),frame=indexOf("Weapon");
        for(std::size_t n=0;n<pack.variants.size();++n) {
            const auto& v=pack.variants[n];const auto& p=v.profile;
            std::vector<weapon::WeaponCompositionEntryV1> entries;
            for(const auto& mod:p.mods){weapon::WeaponCompositionEntryV1 e;e.omodFormId=0x1c000000|mod.localId;e.flags=1;entries.push_back(e);}
            weapon::WeaponCompositionStateV1 state;state.weaponFormId=resolved.weapon;state.weaponGenerationKey=123;state.entryCount=static_cast<std::uint32_t>(entries.size());
            assert(diamond::selectSlideVariant(resolved,state,entries)==static_cast<int>(n));
            const auto bind=[&](const auto& catalog,std::uint64_t generation=123){return diamond::bindSlideSources(p,resolved.weapon,generation,catalog);};
            const auto binding=bind(sources);
            assert(binding.status==diamond::SourceBindingStatus::Ready&&binding.anchor==sources[frame].sourceKey&&binding.count==4);
            std::set<std::string> targetNames;
            for(const auto& target:std::span(binding.targets).first(binding.count)) {
                assert(target.grabMode==weaponparts::WeaponPartGrabModeV1::AttachOnly&&target.groupId==1&&target.flags==258);
                const auto node=std::find_if(sources.begin(),sources.end(),[&](const auto& s){return s.sourceKey==target.sourceKey;});
                assert(node!=sources.end()&&node->bodyId==target.bodyId);targetNames.insert(node->name);
            }
            assert((targetNames==std::set<std::string>{"Parts:0","Slide:0","SlideSping:0","Sights:0"}));
            for(const auto index:p.slideTracks)assert(binding.tracks[index]!=0);
            auto rejected=sources;rejected[bolt].parentKey=sources[barrel].sourceKey;
            assert(bind(rejected).status==diamond::SourceBindingStatus::MissingPart); // Never skip an animated bone.
            rejected=sources;rejected.push_back(sources[bolt]);rejected.back().sourceKey=999;
            assert(bind(rejected).status==diamond::SourceBindingStatus::MissingPart);
            rejected=sources;for(auto& source:rejected)source.bodyId=0x7fffffff;
            assert(bind(rejected).status==diamond::SourceBindingStatus::NoColliders);
            assert(bind(sources,124).status==diamond::SourceBindingStatus::MissingFrame);
            rejected=sources;std::strcpy(rejected[instance].name,"Weapon  (1CFFFFFF)");
            assert(bind(rejected).status==diamond::SourceBindingStatus::MissingPart);
            rejected=sources;std::strcpy(rejected[mount].name,"UnexpectedMount");
            assert(bind(rejected).status==diamond::SourceBindingStatus::MissingPart);
            entries[0].omodFormId=0x1cffffff;assert(diamond::selectSlideVariant(resolved,state,entries)==-1);
            diamond::SlideMotion motion;const diamond::Point contact{1,.3f,.4f};
            const auto point=[&](float value){return diamond::transformPoint(diamond::transform(diamond::sampleSlide(p,p.slideTrack,value)),contact);};
            motion.begin(p,point(0));
            for(unsigned i=0;i<=2*(p.frames-1);++i){const float progress=float(i)/float(2*(p.frames-1));motion.pull(point(progress));assert(std::abs(motion.progress()-progress)<.002f);}
            motion.release();motion.tick(.25f);assert(!motion.active());
        }
    }
    std::ifstream input(argv[1]);nlohmann::json document;input>>document;
    const auto rejects=[&](auto edit){auto bad=document;edit(bad);bool rejected=false;try{(void)diamond::parseSlidePack(bad.dump());}catch(...){rejected=true;}assert(rejected);};
    rejects([](auto& p){p["profiles"].erase(0);});
    rejects([](auto& p){p["profiles"][1]=p["profiles"][0];});
    rejects([](auto& p){p["profiles"][0]["tracks"][0]["runtimePath"]="WEAPON/WeaponBolt";});
    rejects([](auto& p){p["profiles"][0]["tracks"][0]["poses"].erase(0);});
    rejects([](auto& p){p["profiles"][0]["receiver"]="Glock19x.esp:ffffff";});
    std::cout<<"PASS: all 196 profiles against both captured native hierarchies, exact attachment wrappers, slide collider targets and complete strokes\n";
}
