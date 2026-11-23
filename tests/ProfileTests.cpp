#include "Profile.h"
#include "SlideMotion.h"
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
    auto generic=data;generic["format"]="diamond-pistol-pack";generic["weapon"]="IndependentPistol.esp:001234";
    generic["profiles"][0]["source"]["weaponRecord"]=generic["weapon"];
    generic["standardReceiver"]=first["receiver"];generic["magazineAttachPoint"]="Fallout4.esm:05d4d7";
    for(auto& slot:generic["slots"])if(slot["name"]=="Receiver")slot["records"].push_back("IndependentPistol.esp:001235");
    const auto independent=diamond::parseSlidePack(generic.dump());assert(independent.variants.size()==1);
    assert(independent.weapon.plugin=="independentpistol.esp"&&independent.variants[0].profile.tracks.size()==pack.variants[0].profile.tracks.size());
    for(std::size_t i=0;i<pack.variants[0].profile.tracks.size();++i)for(float progress:{0.f,.2f,.7f,1.f})
        assert(diamond::sampleSlide(independent.variants[0].profile,static_cast<unsigned>(i),progress).position==diamond::sampleSlide(pack.variants[0].profile,static_cast<unsigned>(i),progress).position);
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
    rejects([](auto& d){d["version"]=3;});
    rejects([](auto& d){d["weapon"]="Other.esp:123";});
    rejects([](auto& d){d["profiles"][0]["source"]["weaponRecord"]="Other.esp:123";});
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
    nlohmann::json rifle;std::ifstream(std::filesystem::path(argv[1]).parent_path()/"RU556.json")>>rifle;
    data["profiles"][0]["operatingFingers"]=rifle["profiles"][0]["operatingFingers"];
    const auto authored=diamond::parseSlidePack(data.dump()).variants[0].profile;
    for(int h=0;h<2;++h)for(int i=0;i<15;++i) {
        const auto& raw=data["profiles"][0]["operatingFingers"][h]["fingerLocalTransforms"][i];
        const diamond::Point point{2,-3,5};const auto transformed=diamond::transformPoint(authored.operatingFingers[h].joints[i],point);
        for(int row=0;row<3;++row) {
            float expected=raw["translate"][row];
            for(int col=0;col<3;++col)expected+=raw["rotate"][row*3+col].get<float>()*raw["scale"].get<float>()*point[col];
            assert(std::abs(expected-transformed[row])<.0001f);
        }
    }
    {   // One authored hand is accepted; the other keeps ROCK's pose.
        auto single=data;single["profiles"][0]["operatingFingers"].erase(1);
        const auto one=diamond::parseSlidePack(single.dump()).variants[0].profile;
        assert((one.operatingFingers[0].hand==rock::api::Hand::None)!=(one.operatingFingers[1].hand==rock::api::Hand::None));
    }
    rejects([](auto& d){d["profiles"][0]["operatingFingers"]=nlohmann::json::array();});
    rejects([](auto& d){d["profiles"][0]["operatingFingers"][1]["hand"]="left";});
    rejects([](auto& d){d["profiles"][0]["operatingFingers"][0]["placement"]={};});
    rejects([](auto& d){d["profiles"][0]["operatingFingers"][0]["fingerLocalTransformMask"]=1;});
    rejects([](auto& d){d["profiles"][0]["operatingFingers"][0]["fingerLocalTransforms"].erase(0);});
    rejects([](auto& d){d["profiles"][0]["operatingFingers"][0]["fingerLocalTransforms"][0]["rotate"][0]=10;});
    std::cout<<"PASS: native slide pack validation, retained sample endpoints, finger-only matrices and quaternion interpolation\n";
}
