#include "Admission.h"
#include "SourcePath.h"
#include "SlideMotion.h"
#include <nlohmann/json.hpp>
#include <cassert>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <set>

using namespace rock::api;
int main(int argc,char** argv) {
    if(argc==2&&std::string_view(argv[1])=="--authored-helpers") {
        const auto path=diamond::authoredRuntimePath("Weapon/WeaponMagazine/WeaponMagazineChild1","Mag/WeaponMagazine/WeaponMagazineHelper/WeaponMagazineChild1");
        assert(path=="Weapon/WeaponMagazine/WeaponMagazineHelper/WeaponMagazineChild1");
        std::array<weaponparts::SourceV1,5> nodes{};const char* names[]={"Weapon","P-Mag","WeaponMagazine","WeaponMagazineHelper","WeaponMagazineChild1"};
        for(std::size_t i=0;i<nodes.size();++i){nodes[i].sourceKey=i+1;nodes[i].parentKey=i;nodes[i].weaponGenerationKey=77;std::strcpy(nodes[i].name,names[i]);}
        assert(!diamond::resolveSource("Weapon/WeaponMagazine/WeaponMagazineChild1",123,77,nodes));
        assert(diamond::resolveSource(path,123,77,nodes)==5);
        nodes[4].parentKey=2;assert(!diamond::resolveSource(path,123,77,nodes));nodes[4].parentKey=4;
        auto duplicate=std::vector<weaponparts::SourceV1>(nodes.begin(),nodes.end());duplicate.push_back(nodes.back());duplicate.back().sourceKey=6;
        assert(!diamond::resolveSource(path,123,77,duplicate));
        assert(diamond::authoredRuntimePath("Weapon/WeaponBolt","Scene Root/WeaponBolt")=="Weapon/WeaponBolt");
        assert(diamond::authoredRuntimePath("Weapon/OtherBone/WeaponMagazineChild1","Mag/WeaponMagazine/WeaponMagazineHelper/WeaponMagazineChild1")=="Weapon/OtherBone/WeaponMagazineChild1");
        std::cout<<"PASS authored helper insertion, exact live binding and ambiguous/wrong-parent rejection\n";return 0;
    }
    if(argc==2&&std::string_view(argv[1])=="--magazine-spare-mount") {
        // Hierarchy observed for all four G3 records in the 2026-10-09 run.
        for(const auto form:{0x28000800u,0x2800109fu,0x28002092u,0x280037a8u}) {
            std::array<weaponparts::SourceV1,6> sources{};
            const char* names[]={"Weapon","","P-Receiver","P-Mag","WeaponOptics2","Optics2Helper"};
            for(std::size_t i=0;i<sources.size();++i) {
                sources[i].sourceKey=i+1;sources[i].parentKey=i;sources[i].weaponGenerationKey=77;
                std::strcpy(sources[i].name,names[i]);
            }
            std::snprintf(sources[1].name,sizeof(sources[1].name),"Weapon  (%08X)",form);
            constexpr auto path="Weapon/WeaponOptics2/Optics2Helper";
            assert(diamond::resolveSource(path,form,77,sources)==6);
            bool absent=true;
            assert(diamond::resolveSource(path,form,77,sources,&absent)==6&&!absent);
            assert(!diamond::resolveSource("Weapon/WeaponOptics2/RemovedHelper",form,77,sources,&absent)&&absent);
            assert(!diamond::resolveSource(path,form,78,sources,&absent)&&!absent);
            for(const auto* bone:{"WeaponExtra4","WeaponMagazineChild1"}) {
                std::strcpy(sources[4].name,bone);
                const auto custom=std::string("Weapon/")+bone+"/Optics2Helper";
                assert(diamond::resolveSource(custom,form,77,sources)==6);
            }
            std::strcpy(sources[4].name,"WeaponOptics2");

            assert(!diamond::resolveSource(path,form+1,77,sources));
            assert(!diamond::resolveSource(path,form,78,sources));
            std::strcpy(sources[3].name,"WrongMount");
            assert(!diamond::resolveSource(path,form,77,sources));
            std::strcpy(sources[3].name,"P-Mag");
            assert(!diamond::resolveSource("Weapon/Optics2Helper",form,77,sources));
            auto ambiguous=std::vector<weaponparts::SourceV1>(sources.begin(),sources.end());
            auto duplicate=sources.back();duplicate.sourceKey=7;ambiguous.push_back(duplicate);
            assert(!diamond::resolveSource(path,form,77,ambiguous,&absent)&&!absent);
        }
        std::cout<<"PASS magazine-mounted spare: four live weapon identities, wrong mounts, generations and ambiguity\n";
        return 0;
    }

    if(argc==3&&std::string_view(argv[1])=="--srep") {
        const auto pack=diamond::loadSlidePack(argv[2]);
        diamond::ResolvedSlidePack resolved;resolved.weapon=0x2400213f;
        resolved.magazineAttachPoint=pack.magazineAttachPoint.localId;
        resolved.standardReceiver=0x24000000|pack.standardReceiver.localId;
        for(const auto& v:pack.variants)resolved.variants.push_back({0x24000000|v.receiver.localId,0x24000000|v.magazine.localId,0});
        for(const auto& key:pack.embeddedMagazineReceivers)resolved.embeddedMagazineReceivers.push_back(0x24000000|key.localId);
        weapon::WeaponCompositionStateV1 state;state.weaponFormId=resolved.weapon;state.weaponGenerationKey=6597056011711789231ull;state.entryCount=3;
        std::array<weapon::WeaponCompositionEntryV1,3> entries{};
        entries[0].omodFormId=0x2400c7b7;entries[0].attachPointFormId=0x24004;entries[0].flags=13;
        entries[1].omodFormId=0x2400c7d7;entries[1].attachPointFormId=0x5d4d7;entries[1].flags=13;
        entries[2].omodFormId=0x2400c82d;entries[2].attachPointFormId=0x24017217;entries[2].flags=5;
        assert(resolved.magazineAttachPoint==0x24004);
        const auto selected=diamond::selectSlideVariant(resolved,state,entries);
        assert(selected>=0&&resolved.variants[selected].magazine==entries[1].omodFormId);
        entries[0].omodFormId=0x24ffffff;assert(diamond::selectSlideVariant(resolved,state,entries)>=0);
        entries[1].omodFormId=0x24fffffe;assert(diamond::selectSlideVariant(resolved,state,entries)<0);
        std::cout<<"PASS SREP live magazine slot overrides erroneous receiver-slot metadata; unknown receiver retained, unknown magazine rejected\n";return 0;
    }
    assert(argc==3);const auto pack=diamond::loadSlidePack(argv[1]);
    assert(pack.variants.size()==196);
    diamond::ResolvedSlidePack resolved;resolved.weapon=0x1c000f9b;
    resolved.magazineAttachPoint=0x5d4d7;resolved.standardReceiver=0x1c000faf;
    for(const auto& v:pack.variants)resolved.variants.push_back({0x1c000000|v.receiver.localId,0x1c000000|v.magazine.localId});
    // Actual failed 13:58 composition: Hair Trigger receiver + 22-round magazine
    // and the verified Glock Pack ACRO sight. This previously rejected 081E.
    std::vector<weapon::WeaponCompositionEntryV1> observed;
    for(const auto form:{0x1c0026e8u,0x1c000fa8u,0x1c000f9eu,0x1c000f9fu,0x1c000fa5u,0xfe00d81eu,0x1c00bed0u,0x1c001f41u,0x1c003db2u,0x1c006b31u}) {
        weapon::WeaponCompositionEntryV1 entry;entry.omodFormId=form;entry.flags=1;observed.push_back(entry);
    }
    weapon::WeaponCompositionStateV1 observedState;observedState.weaponFormId=resolved.weapon;observedState.weaponGenerationKey=123;observedState.entryCount=static_cast<std::uint32_t>(observed.size());
    const auto observedVariant=diamond::selectSlideVariant(resolved,observedState,observed);assert(observedVariant>=0);
    assert(resolved.variants[observedVariant].receiver==0x1c000fa8&&resolved.variants[observedVariant].magazine==0x1c000fa5);
    auto sparse=resolved;sparse.variants={resolved.variants[observedVariant]};
    assert(diamond::selectSlideVariant(sparse,observedState,observed)==0);
    auto unconfigured=observed;unconfigured[1].omodFormId=sparse.standardReceiver;
    // The standard receiver has no curve here: any authored receiver's is used.
    assert(diamond::selectSlideVariant(sparse,observedState,unconfigured)==0);
    observed[5].omodFormId=0xfe00dfffu;assert(diamond::selectSlideVariant(resolved,observedState,observed)==observedVariant);
    observed[1].omodFormId=0xfe00dff0u;
    const auto standard=diamond::selectSlideVariant(resolved,observedState,observed);assert(standard>=0);
    assert(resolved.variants[standard].receiver==resolved.standardReceiver&&resolved.variants[standard].magazine==0x1c000fa5);
    observed[4].omodFormId=0xfe00dff1u;observed[4].attachPointFormId=resolved.magazineAttachPoint;observed[4].flags|=4;
    assert(diamond::selectSlideVariant(resolved,observedState,observed)==-1);
    // A magazine record sharing an authored magazine's model reuses it.
    const auto sameModel=[](std::uint32_t actual,std::uint32_t authored)noexcept{return actual==0xfe00dff1u&&authored==0x1c000fa5u;};
    const auto shared=diamond::selectSlideVariant(resolved,observedState,observed,sameModel);
    assert(shared>=0&&resolved.variants[shared].magazine==0x1c000fa5);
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
            weapon::WeaponCompositionEntryV1 extra;extra.omodFormId=0x1cffffff;extra.flags=1;entries.push_back(extra);++state.entryCount;
            assert(diamond::selectSlideVariant(resolved,state,entries)==static_cast<int>(n));
            entries.back().attachPointFormId=resolved.magazineAttachPoint;entries.back().flags|=4;assert(diamond::selectSlideVariant(resolved,state,entries)==-1);
            entries.back().flags|=2;assert(diamond::selectSlideVariant(resolved,state,entries)==static_cast<int>(n));
            diamond::SlideMotion motion;const diamond::Point contact{1,.3f,.4f};
            const auto start=diamond::transformPoint(diamond::transform(diamond::sampleSlide(p,p.slideTrack,0)),contact);
            const auto closed=diamond::sampleSlide(p,p.slideTrack,0),open=diamond::sampleSlide(p,p.slideTrack,1);
            // Controller input is the straight measured stroke; visible poses
            // retain their native nonuniform timing and rotations.
            const auto point=[&](float value){auto position=start;for(int axis=0;axis<3;++axis)position[axis]+=value*(open.position[axis]-closed.position[axis]);return position;};
            motion.begin(p,point(0));
            for(unsigned i=0;i<=2*(p.frames-1);++i){const float progress=float(i)/float(2*(p.frames-1));motion.pull(point(progress));assert(std::abs(motion.progress()-progress)<.002f);}
            motion.release();motion.tick(.25f);assert(!motion.active());
        }
    }
    std::ifstream input(argv[1]);nlohmann::json document;input>>document;
    const auto rejects=[&](auto edit){auto bad=document;edit(bad);bool rejected=false;try{(void)diamond::parseSlidePack(bad.dump());}catch(...){rejected=true;}assert(rejected);};
    rejects([](auto& p){p["profiles"][1]=p["profiles"][0];});
    rejects([](auto& p){p["profiles"][0]["tracks"][0]["runtimePath"]="WEAPON/WeaponBolt";});
    rejects([](auto& p){p["profiles"][0]["tracks"][0]["poses"].erase(0);});
    rejects([](auto& p){p["profiles"][0]["receiver"]="Glock19x.esp:ffffff";});
    std::cout<<"PASS: all 196 profiles against both captured native hierarchies, exact attachment wrappers, slide collider targets and complete strokes\n";
}
