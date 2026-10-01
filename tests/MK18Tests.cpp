#include "Admission.h"
#include "Magazine.h"
#include "GrabLocations.h"
#include "ReloadSounds.h"
#include <nlohmann/json.hpp>
#include <cassert>
#include <cmath>
#include <cstring>
#include <fstream>
#include <set>

using namespace diamond;
using namespace rock::api;
int main(int argc,char** argv) {
    assert(argc==3);const std::filesystem::path root=argv[1];
    std::ifstream capture(argv[2]);nlohmann::json evidence;capture>>evidence;assert(evidence["snapshots"].size()==2);
    const auto allPoints=loadGrabLocations(root/"GrabLocations.json");
    std::set<std::uint32_t> worldForms;
    for(const auto* name:{"MK18","MK18Empire"}) {
        const bool empire=std::string_view(name)=="MK18Empire";
        auto pack=loadSlidePack(root/(std::string(name)+".json"));
        const auto mags=loadMagazines(root/(std::string(name)+"Magazines.json"));
        const auto sounds=loadSounds(root/(std::string(name)+"Sounds.json"));
        validateMagazineCoverage(pack,mags);validateSoundCoverage(pack,sounds);
        assert(pack.variants.size()==(empire?329:54)&&mags.size()==(empire?47:27));
        assert(pack.requiresOverride==empire&&pack.overrideMarker==FormKey({"mk18attachmentoverhaul.esp",0x19e}));
        assert(pack.magazineAttachPoint==FormKey({"mk18.esp",0xfa7})&&pack.operatingAttachPoint==FormKey({"mk18.esp",0x4600}));
        std::vector<GrabLocations> points;
        for(const auto& g:allPoints)if(matchesGrabSource(pack,g))points.push_back(g);
        assert(applyGrabLocations(pack,points)==pack.variants.size());
        for(const auto& snapshot:evidence["snapshots"]) {
            std::vector<weaponparts::SourceV1> observed;
            for(const auto& item:snapshot["sources"]) {
                weaponparts::SourceV1 s;s.sourceKey=item["key"];s.parentKey=item["parent"];s.bodyId=item["body"];s.weaponGenerationKey=77;
                const auto name=item["name"].get<std::string>();assert(name.size()<sizeof(s.name));std::strcpy(s.name,name.c_str());observed.push_back(s);
            }
            const auto mount=std::find_if(observed.begin(),observed.end(),[](const auto& s){return std::strcmp(s.name,"P-ModChargingHandle")==0;});assert(mount!=observed.end());
            for(const auto& v:pack.variants) {
                const auto b=bindSlideSources(v.profile,0x2c000f9d,77,observed);
                assert(b.status==SourceBindingStatus::Ready&&b.count>0);
                for(auto index:v.profile.slideTracks)assert(b.tracks[index]);
                assert(resolveSource("Weapon/WeaponMagazine",0x2c000f9d,77,observed));
                auto invalid=observed;std::strcpy(invalid[mount-observed.begin()].name,"UnknownHandleMount");
                assert(bindSlideSources(v.profile,0x2c000f9d,77,invalid).status==SourceBindingStatus::MissingPart);
                invalid=observed;std::strcpy(invalid[mount-observed.begin()].name,"WeaponExtra2");
                assert(bindSlideSources(v.profile,0x2c000f9d,77,invalid).status==SourceBindingStatus::MissingPart);
                assert(bindSlideSources(v.profile,0x2cffffff,77,observed).status==SourceBindingStatus::MissingPart);
                assert(bindSlideSources(v.profile,0x2c000f9d,78,observed).status==SourceBindingStatus::MissingFrame);
            }
        }
        const auto form=[](const FormKey& key){return (key.plugin=="mk18.esp"?0x12000000u:0x13000000u)|key.localId;};
        ResolvedSlidePack resolved;resolved.weapon=form(pack.weapon);resolved.standardReceiver=form(pack.standardReceiver);
        resolved.magazineAttachPoint=form(pack.magazineAttachPoint);resolved.operatingAttachPoint=form(pack.operatingAttachPoint);
        for(const auto& v:pack.variants)resolved.variants.push_back({form(v.receiver),form(v.magazine),form(v.operatingPart)});
        for(std::size_t i=0;i<pack.variants.size();++i) {
            const auto& v=pack.variants[i];const auto& p=v.profile;
            assert(p.mechanism==Mechanism::ChargingHandle&&p.tracks.size()==2&&p.grabPoints&&p.grabPoints->size()==2);
            assert(p.tracks[p.slideTrack].record==v.operatingPart);
            const auto closed=transform(sampleMechanism(p,p.slideTrack,0,false,false)),rear=transform(sampleMechanism(p,p.slideTrack,1,false,false));
            float length=0;for(int a=0;a<3;++a)length+=std::pow(rear.translate[a]-closed.translate[a],2.f);
            assert(length>25&&length<55); // Actual native stroke, in game units.
            const auto fire=transform(sampleMechanism(p,p.slideTrack,0,false,false,p.fireDuration*.3f));
            for(int a=0;a<3;++a)assert(std::abs(fire.translate[a]-closed.translate[a])<.0001f);
            std::array<weapon::WeaponCompositionEntryV1,3> entries{};
            entries[0].omodFormId=form(v.receiver);entries[1].omodFormId=form(v.magazine);entries[2].omodFormId=form(v.operatingPart);
            for(auto& e:entries)e.flags=5;
            entries[1].attachPointFormId=resolved.magazineAttachPoint;entries[2].attachPointFormId=resolved.operatingAttachPoint;
            weapon::WeaponCompositionStateV1 state;state.weaponFormId=resolved.weapon;state.weaponGenerationKey=77;state.entryCount=3;
            assert(selectSlideVariant(resolved,state,entries)==static_cast<int>(i));
            entries[0].omodFormId=0xfe00aaaa;assert(selectSlideVariant(resolved,state,entries)==static_cast<int>(i));
            entries[2].omodFormId=0xfe00bbbb;assert(selectSlideVariant(resolved,state,entries)==-1);
        }
        for(const auto& m:mags){assert(worldForms.insert(m.fullForm.localId).second&&worldForms.insert(m.emptyForm.localId).second);assert(m.fullForm.localId>=0x832&&m.rightGrip.hand==Hand::Right);
            assert(m.parts.size()==1&&m.parts.front().name=="WeaponMagazine"); // Other captured tracks have no geometry.
        }
        // The independent handle NIF and magazine root are exact allowed
        // wrappers, not permission to ignore arbitrary graph ancestry.
        std::vector<weaponparts::SourceV1> sources;
        const auto add=[&](const char* name,std::uint64_t parent){weaponparts::SourceV1 s;s.sourceKey=sources.size()+1;s.parentKey=parent;s.weaponGenerationKey=77;s.bodyId=0x7fffffff;std::strcpy(s.name,name);sources.push_back(s);return s.sourceKey;};
        const auto weapon=add("Weapon",0),receiver=add("WEAPON",weapon),mount=add("ChargingHandle",receiver),handle=add("WeaponExtra1",mount);
        add("WeaponBolt",receiver);const auto mag=add("Mag",receiver);add("WeaponMagazine",mag);add("WeaponExtra3",mag);
        assert(resolveSource("Weapon/WeaponExtra1",resolved.weapon,77,sources)==handle);
        assert(resolveSource("Weapon/WeaponMagazine",resolved.weapon,77,sources));
        std::strcpy(sources[mount-1].name,"WrongMount");assert(!resolveSource("Weapon/WeaponExtra1",resolved.weapon,77,sources));
        auto invalid=points;invalid[0].model="unsupported.nif";bool rejected=false;
        try{applyGrabLocations(pack,invalid);}catch(...){rejected=true;}assert(rejected);
    }
    assert(worldForms.size()==148);
}
