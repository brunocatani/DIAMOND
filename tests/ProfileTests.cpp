#include "Profile.h"
#include <nlohmann/json.hpp>
#include <cassert>
#include <cmath>
#include <fstream>
#include <iostream>

int main(int argc,char** argv) {
    assert(argc==2);std::ifstream input(argv[1]);nlohmann::json data;input>>data;
    // Reduce the real pack to one complete selection for malformed-input tests.
    const auto first=data["profiles"][0];data["profiles"]=nlohmann::json::array({first});
    for(auto& slot:data["slots"]){
        if(slot["name"]=="Receiver")slot["records"]=nlohmann::json::array({first["receiver"]});
        if(slot["name"]=="Magazine")slot["records"]=nlohmann::json::array({first["magazine"]});
    }
    const auto pack=diamond::parseSlidePack(data.dump());assert(pack.variants.size()==1);
    const auto& profile=pack.variants[0].profile;
    assert(profile.weapon.localId==0xf9b&&profile.framePath=="Weapon");
    for(const auto track:profile.slideTracks) {
        assert(diamond::sampleSlide(profile,track,0).position==profile.tracks[track].poses.back().position);
        assert(diamond::sampleSlide(profile,track,1).position==profile.tracks[track].poses.front().position);
        const auto middle=diamond::sampleSlide(profile,track,.5f);
        float norm=0;for(const auto v:middle.quaternion)norm+=v*v;assert(std::abs(norm-1)<.0001f);
    }
    const auto rejects=[&](auto edit){auto invalid=data;edit(invalid);bool failed=false;
        try{(void)diamond::parseSlidePack(invalid.dump());}catch(const std::exception&){failed=true;}assert(failed);};
    rejects([](auto& d){d["version"]=2;});
    rejects([](auto& d){d["weapon"]="Other.esp:123";});
    rejects([](auto& d){d["profiles"][0]["source"]["weaponRecord"]="Other.esp:123";});
    rejects([](auto& d){d["profiles"][0]["source"]["animationSha256"]="bad";});
    rejects([](auto& d){d["profiles"][0]["space"]="world";});
    rejects([](auto& d){d["profiles"][0]["openFrame"]=99;});
    rejects([](auto& d){d["profiles"][0]["openFrame"]=.5;});
    rejects([](auto& d){d["profiles"][0]["springReturn"]=false;});
    rejects([](auto& d){d["profiles"][0]["framePath"]="WEAPON";});
    rejects([](auto& d){d["profiles"][0]["sourceFirstFrame"]=0;});
    rejects([](auto& d){d["profiles"][0]["tracks"][0]["anchor"]["record"]="Glock19x.esp:ffffff";});
    rejects([](auto& d){d["profiles"][0]["tracks"][0]["anchor"]["name"]="WrongNode";});
    rejects([](auto& d){d["profiles"][0]["tracks"][0]["poses"][1][8]=2;});
    rejects([](auto& d){d["profiles"][0]["tracks"][0]["poses"][1][6]=0;});
    rejects([](auto& d){d["profiles"][0]["tracks"][0]["poses"].erase(1);});
    rejects([](auto& d){d["profiles"][0]["tracks"][1]=d["profiles"][0]["tracks"][0];});
    rejects([](auto& d){d["profiles"][0]["slideTrack"]=63;});
    rejects([](auto& d){d["profiles"][0]["source"]["mods"].push_back(d["profiles"][0]["source"]["mods"][0]);});
    std::cout<<"PASS: native slide pack validation, retained sample endpoints and quaternion interpolation\n";
}
