#include "GrabLocations.h"
#include "Admission.h"
#include "SlideDriver.h"
#include <nlohmann/json.hpp>
#include <cassert>
#include <cstring>
#include <fstream>
#include <iostream>

namespace {
using namespace rock::api;
using Json=nlohmann::json;
bool targets{},failPoints{},failClear{};
unsigned registrations{},clears{};
std::vector<weaponparts::v1_3::GrabPoint> received;
Status ROCK_CALL setPose(OwnerToken,const animation::HandVisualAuthorityRequestV1*) noexcept {assert(false);return Status::InvalidArgument;}
Status ROCK_CALL clearPose(OwnerToken,Hand) noexcept {assert(false);return Status::InvalidArgument;}
Status ROCK_CALL setTargets(OwnerToken,const weaponparts::WeaponPartTargetV1*,std::uint32_t count) noexcept {assert(count);targets=true;return Status::Ok;}
Status ROCK_CALL clearTargets(OwnerToken) noexcept {++clears;if(failClear){failClear=false;return Status::Busy;}targets=false;received.clear();return Status::Ok;}
Status ROCK_CALL points(OwnerToken,const weaponparts::v1_3::GrabPoint* p,std::uint32_t count) noexcept {
    assert(targets);++registrations;if(failPoints)return Status::GenerationMismatch;
    received.assign(p,p+count);return Status::Ok;
}
template<class F>void rejected(F&& f){bool threw=false;try{f();}catch(const std::exception&){threw=true;}assert(threw);}
}
int main(int argc,char** argv) {
    assert(argc==3);const auto folder=std::filesystem::path(argv[1]);
    // Keep the real picked fixture stable when the user's live policies change.
    auto ru=diamond::loadSlidePack(folder/"RU556.json");const auto authored=diamond::loadGrabLocations(argv[2]);
    assert(diamond::applyGrabLocations(ru,authored)==8);
    for(const auto& v:ru.variants){assert(v.profile.grabPoints&&v.profile.grabPoints->size()==2);assert(v.profile.tracks[v.profile.slideTrack].name=="WeaponExtra1");}
    std::ifstream file(argv[2]);Json baseline;file>>baseline;
    for(const auto* field:{"sourceModel","sourcePath","sourceName","group"}){
        auto invalid=baseline;invalid["locations"][0][field]="wrong";
        rejected([&]{auto values=diamond::parseGrabLocations(invalid.dump());diamond::applyGrabLocations(ru,values);});
    }
    const auto invalidPoint=[&](auto edit){auto invalid=baseline;edit(invalid["locations"][0]["points"]);rejected([&]{diamond::parseGrabLocations(invalid.dump());});};
    invalidPoint([](auto& p){p[1]["id"]=p[0]["id"];});
    invalidPoint([](auto& p){p[0]["radiusGame"]=-1;});
    invalidPoint([](auto& p){p[0]["pointInSource"]=Json::array({1,"2",3});});
    invalidPoint([](auto& p){p[0]["handMask"]=0;});
    invalidPoint([](auto& p){p[0]["handMask"]=1.5;});
    auto invalid=baseline;invalid["locations"].push_back(invalid["locations"][0]);rejected([&]{diamond::parseGrabLocations(invalid.dump());});
    // The same contract applies to a dynamic Glock and both other rifle inputs.
    for(const auto* name:{"Glock","M1A","Timberwolf"}){
        auto pack=diamond::loadSlidePack(folder/(std::string(name)+".json"));
        const bool glock=std::string_view(name)=="Glock";
        assert(diamond::applyGrabLocations(pack,authored)==(glock?0:pack.variants.size()));
        assert(pack.variants[0].profile.grabPoints.has_value()!=glock);
        auto synthetic=authored[0];const auto& p=pack.variants[0].profile;const auto& input=p.tracks[p.slideTrack];
        synthetic.weapon=pack.weapon;synthetic.group=p.mechanism==diamond::Mechanism::Pistol?"slide":p.mechanism==diamond::Mechanism::ManualBolt?"bolt":"operating_handle";
        synthetic.model=input.model;synthetic.path=input.path;synthetic.name=input.name;
        // Serialized casing/slash differences must not change source identity.
        auto json=baseline;json["locations"]=Json::array({baseline["locations"][0]});json["locations"][0]["weapon"]=pack.weapon.plugin+":"+(std::string(name)=="Glock"?"000f9b":std::string(name)=="M1A"?"000f9a":"00206c");
        json["locations"][0]["group"]=synthetic.group;json["locations"][0]["sourceModel"]=input.model;
        json["locations"][0]["sourcePath"]=input.path;json["locations"][0]["sourceName"]=input.name;
        const auto fixture=diamond::parseGrabLocations(json.dump());assert(diamond::applyGrabLocations(pack,fixture)>0);
    }
    auto profile=ru.variants[0].profile;
    diamond::SlideBinding binding;binding.generation=43;binding.weaponForm=100;binding.anchorKey=9;
    for(auto t:profile.slideTracks)binding.trackKeys[t]=200+t;
    weaponparts::WeaponPartTargetV1 target;target.groupId=1;target.weaponGenerationKey=43;target.sourceKey=999;target.grabMode=weaponparts::WeaponPartGrabModeV1::AttachOnly;
    weaponparts::v1_6::Api api{};api.v1_5.v1_4.v1_3.v1_2.v1.setWeaponPartTargetsV1=&setTargets;api.v1_5.v1_4.v1_3.v1_2.v1.clearWeaponPartTargetsV1=&clearTargets;api.setAnchoredOperatingGrabPoints=&points;
    diamond::SlideServices services;services.owner=7;services.parts=&api.v1_5.v1_4.v1_3.v1_2.v1;services.grabLocations=&api;
    animation::ApiV1 animationApi{};animationApi.setHandVisualAuthorityV1=&setPose;animationApi.clearHandVisualAuthorityV1=&clearPose;services.animation=&animationApi;
    diamond::SlideDriver driver;driver.connect(services);
    assert(driver.bind(profile,binding,std::span(&target,1))==Status::Ok);
    assert(received.size()==2&&targets);
    for(std::size_t i=0;i<received.size();++i){const auto& actual=received[i];const auto& saved=(*profile.grabPoints)[i];
        assert(actual.sourceKey==binding.trackKeys[profile.slideTrack]&&actual.sourceKey!=target.sourceKey);
        assert(actual.pointId==i+1&&actual.groupId==1&&actual.weaponGenerationKey==43&&actual.handMask==saved.hands&&actual.radiusGame==saved.radius);
        for(int k=0;k<3;++k)assert(actual.pointInSource[k]==saved.position[k]);
    }
    driver.clear();assert(!targets&&received.empty());
    ++binding.generation;assert(driver.bind(profile,binding,std::span(&target,1))==Status::Ok);assert(received[0].weaponGenerationKey==44);driver.clear();
    services.grabLocations=nullptr;driver.connect(services);const auto before=registrations;
    assert(driver.bind(profile,binding,std::span(&target,1))==Status::UnsupportedMinor&&!targets&&registrations==before);
    services.grabLocations=&api;driver.connect(services);failPoints=true;
    assert(driver.bind(profile,binding,std::span(&target,1))==Status::GenerationMismatch&&!targets&&!driver.bound());
    failClear=true;assert(driver.bind(profile,binding,std::span(&target,1))==Status::GenerationMismatch&&targets&&!driver.bound());
    assert(driver.update({},{}).event==diamond::SlideEvent::Cancelled&&!targets);failPoints=false;
    profile.grabPoints->clear();assert(driver.bind(profile,binding,{})==Status::Ok&&!targets&&driver.bound());driver.clear();
    profile.grabPoints.reset();assert(driver.bind(profile,binding,std::span(&target,1))==Status::Ok&&targets&&received.empty());driver.clear();
    // Explicit empty policy still resolves all animated followers, even when
    // no collision body can be offered for hand acquisition.
    auto empty=ru.variants[0].profile;empty.grabPoints->clear();std::vector<weaponparts::SourceV1> sources(1+empty.tracks.size());
    sources[0].sourceKey=1;std::strcpy(sources[0].name,"Weapon");
    for(std::size_t i=0;i<empty.tracks.size();++i){sources[i+1].sourceKey=10+i;sources[i+1].parentKey=1;std::strcpy(sources[i+1].name,empty.tracks[i].name.c_str());}
    for(auto& source:sources){source.weaponGenerationKey=1;source.bodyId=0x7fffffff;}
    const auto disabled=diamond::bindSlideSources(empty,100,1,sources);assert(disabled.status==diamond::SourceBindingStatus::Ready&&disabled.count==0);
    std::cout<<"PASS authored identity, all mechanism contracts, exact native source registration, rebind, rejection cleanup, disabled and legacy acquisition\n";
}
