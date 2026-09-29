#include "Admission.h"
#include <nlohmann/json.hpp>
#include <cassert>
#include <cmath>
#include <cstring>
#include <iostream>

namespace {
using Json=nlohmann::json;
Json fixture() {
    const Json anchors=Json::array({
        {{"kind","animated-part"},{"record","Glock19x.esp:000fae"},{"model","receiver.nif"},{"path","WEAPON/WeaponBolt"},{"name","WeaponBolt"}},
        {{"kind","animated-part"},{"record","Glock19x.esp:001770"},{"model","magazine.nif"},{"path","Mag/WeaponMagazine"},{"name","WeaponMagazine"}},
        {{"kind","animated-part"},{"record","Glock19x.esp:001770"},{"model","magazine.nif"},{"path","Mag/WeaponExtra3"},{"name","WeaponExtra3"}}
    });
    Json tracks=Json::array(),slide=Json::array(),magazine=Json::array();
    for(std::uint32_t i=0;i<3;++i) {
        tracks.push_back({{"anchor",anchors[i]},{"poses",Json::array({
            Json::array({0,0,0,0,0,0,1,1,1,1}),Json::array({4,0,0,0,0,0,-1,1,1,1}),Json::array({10,0,0,0,0,0,1,1,1,1})})}});
        auto group=anchors[i];group["track"]=i;
        if(i==0)slide.push_back(group);else magazine.push_back(group);
    }
    Json recipe{{"format","reload-maker-reload-recipe"},{"version",1},{"space","weapon-local"},{"id","test"},
        {"duration",1.0},{"frames",3},{"tracks",tracks},
        {"source",{{"weaponRecord","Glock19x.esp:000f9b"},{"animation","wpnreload.hkx"},{"animationSha256",std::string(64,'a')},
            {"mods",Json::array({Json{{"record","Glock19x.esp:000fae"}},Json{{"record","Glock19x.esp:001770"}}})}}}};
    return {{"format","reload-maker-simulation"},{"version",1},{"recipeId","test"},{"sourceRecipe",recipe},
        {"slideTrack",0},{"magazineTrack",1},{"slideTracks",slide},{"magazineTracks",magazine},
        {"openFrame",0},{"closedFrame",2},{"springReturn",true},
        {"magazineInteraction",{{"version",1},{"outwardInWeapon",Json::array({0,0,-1})},{"handleInWeapon",Json::array({0,0,0})},
            {"travel",10.0},{"captureRadius",1.0},{"releaseMargin",0.6},{"animationSeconds",0.6},
            {"emptyTrack",2},{"fullTrack",1},{"sharedBody",false}}}};
}
template<class Edit>void rejects(Edit edit){auto data=fixture();edit(data);bool failed=false;
    try{(void)diamond::parseProfile(data.dump());}catch(const std::exception&){failed=true;}assert(failed);}
}
int main() {
    const auto profile=diamond::parseProfile(fixture().dump());
    assert(profile.weapon.localId==0xf9b&&profile.mods.size()==2&&profile.tracks.size()==3);
    assert(diamond::sampleSlide(profile,0,0).position[0]==10);
    assert(diamond::sampleSlide(profile,0,1).position[0]==0);
    assert(diamond::sampleSlide(profile,0,.75f).position[0]==2); // Keeps middle keys, not endpoint-only lerp.
    assert(std::abs(std::abs(diamond::sampleSlide(profile,0,.75f).quaternion[3])-1)<.0001f);
    rejects([](auto& d){d["version"]=2;});
    rejects([](auto& d){d["recipeId"]="stale";});
    rejects([](auto& d){d["sourceRecipe"]["source"]["weaponRecord"]="Other.esp:123";});
    rejects([](auto& d){d["sourceRecipe"]["space"]="world";});
    rejects([](auto& d){d["openFrame"]=99;});
    rejects([](auto& d){d["openFrame"]=.5;});
    rejects([](auto& d){d["slideTracks"][0]["name"]="WrongNode";});
    rejects([](auto& d){d["sourceRecipe"]["tracks"][0]["poses"][1][8]=2;});
    rejects([](auto& d){d["sourceRecipe"]["tracks"][0]["poses"][1][6]=0;});
    rejects([](auto& d){d["sourceRecipe"]["tracks"][0]["poses"].erase(1);});
    rejects([](auto& d){d["magazineInteraction"]["outwardInWeapon"]=Json::array({0,0,0});});
    rejects([](auto& d){d["magazineInteraction"]["emptyTrack"]=0;});
    rejects([](auto& d){d["magazineInteraction"]["sharedBody"]=true;});
    auto originalExport=fixture();originalExport["magazineInteraction"].erase("sharedBody");
    assert(!diamond::parseProfile(originalExport.dump()).rail.sharedBody);

    using namespace rock::api;
    diamond::ResolvedForms expected{100,{200,300},2};
    weapon::WeaponCompositionStateV1 composition;composition.weaponFormId=100;composition.weaponGenerationKey=9;composition.entryCount=2;
    std::array<weapon::WeaponCompositionEntryV1,2> entries;
    entries[0].omodFormId=300;entries[1].omodFormId=200;entries[0].flags=entries[1].flags=1;
    assert(diamond::matchesComposition(expected,composition,entries));
    entries[1].omodFormId=201;assert(!diamond::matchesComposition(expected,composition,entries));
    entries[1].omodFormId=300;assert(!diamond::matchesComposition(expected,composition,entries));
    entries[1].omodFormId=200;entries[1].flags=3;assert(!diamond::matchesComposition(expected,composition,entries));

    std::array<weaponparts::SourceV1,4> sources;
    for(std::size_t i=0;i<sources.size();++i){sources[i].sourceKey=i+1;sources[i].weaponGenerationKey=9;}
    std::strcpy(sources[0].name,"WEAPON");std::strcpy(sources[1].name,"WeaponBolt");sources[1].parentKey=1;
    std::strcpy(sources[2].name,"Other");std::strcpy(sources[3].name,"WeaponBolt");sources[3].parentKey=3;
    assert(diamond::resolveSource("WEAPON/WeaponBolt",9,sources)==2);
    assert(diamond::resolveSource("WEAPON/WeaponBolt",10,sources)==0);
    assert(diamond::resolveSource("WeaponBolt",9,sources)==0); // Duplicate leaf is ambiguous.
    sources[3].parentKey=1;assert(diamond::resolveSource("WEAPON/WeaponBolt",9,sources)==0);
    sources[1].parentKey=2;assert(diamond::resolveSource("WEAPON/WeaponBolt",9,std::span(sources).first(2))==0);
    std::cout<<"PASS: export validation, authored curve sampling, exact configuration and unambiguous source admission\n";
}
