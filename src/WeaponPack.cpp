#include "Profile.h"
#include "SlideMotion.h"
#include "OperatingFingers.h"
#include "SourcePath.h"
#include "ProfileTables.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <stdexcept>
#include <set>
#include <tuple>

namespace diamond {
namespace {
using Json=nlohmann::json;
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
FormKey key(const Json& j) {
    const auto s=j.get<std::string>();const auto split=s.find(':');
    require(split!=std::string::npos&&split>0&&split<255,"Invalid weapon record");
    FormKey k{s.substr(0,split)};
    require(k.plugin.find_first_of("/\\") == std::string::npos,"Invalid plugin filename");
    std::transform(k.plugin.begin(),k.plugin.end(),k.plugin.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
    const auto r=std::from_chars(s.data()+split+1,s.data()+s.size(),k.localId,16);
    require(r.ec==std::errc{}&&r.ptr==s.data()+s.size()&&k.localId&&k.localId<=0xffffff,"Invalid local form");return k;
}
Pose pose(const Json& j) {
    const auto v=j.get<std::array<float,10>>();
    for(const auto n:v)require(std::isfinite(n),"Nonfinite mechanism sample");
    require(v[7]>0&&std::abs(v[7]-v[8])<.0001f&&std::abs(v[7]-v[9])<.0001f,"Invalid sample scale");
    Pose p{{v[0],v[1],v[2]},{v[3],v[4],v[5],v[6]},v[7]};
    float norm=0;for(auto q:p.quaternion)norm+=q*q;require(std::abs(norm-1)<.001f,"Invalid sample rotation");
    require(validTransform(transform(p)),"Invalid mechanism transform");return p;
}
std::vector<Pose> poses(const Json& j) {
    require(j.is_array()&&j.size()>=2&&j.size()<=8192,"Invalid mechanism curve size");
    std::vector<Pose> out;out.reserve(j.size());for(const auto& v:j)out.push_back(pose(v));return out;
}
std::vector<float> progress(const Json& j) {
    auto p=j.get<std::vector<float>>();require(p.size()>=2&&p.size()<=8192&&p.front()==0&&p.back()==1,"Invalid mechanism progress endpoints");
    for(std::size_t i=1;i<p.size();++i)require(std::isfinite(p[i])&&p[i]>=p[i-1]&&p[i]<=1,"Nonmonotonic mechanism progress");return p;
}
Pose sample(const std::vector<Pose>& p,float frame) {
    frame=std::clamp(frame,0.f,float(p.size()-1));const auto a=static_cast<std::size_t>(frame);
    return interpolate(p[a],p[std::min(a+1,p.size()-1)],frame-float(a));
}
Pose sample(const std::vector<Pose>& p,const std::vector<float>& keys,float u) {
    const auto next=std::upper_bound(keys.begin(),keys.end(),u);
    const auto b=std::min(static_cast<std::size_t>(next-keys.begin()),p.size()-1),a=b?b-1:0;
    const float span=keys[b]-keys[a];return interpolate(p[a],p[b],span>0?std::clamp((u-keys[a])/span,0.f,1.f):0.f);
}
}
SlidePack parseWeaponPack(std::string_view bytes) {
    const auto j=Json::parse(bytes);require(j.at("version")==1||j.at("version")==2,"Unsupported weapon pack version");
    CurveTable curves(j,poses);
    std::set<std::tuple<std::string,std::uint32_t,std::string,std::uint32_t,std::string,std::uint32_t>> selectors;
    SlidePack pack;pack.weapon=key(j.at("weapon"));pack.standardReceiver=key(j.at("standardReceiver"));
    if(j.contains("weaponAliases")) {
        const auto& list=j.at("weaponAliases");require(list.is_array()&&list.size()<=32,"Invalid weapon aliases");
        for(const auto& item:list) {
            const auto value=key(item);
            require(value!=pack.weapon&&std::find(pack.weaponAliases.begin(),pack.weaponAliases.end(),value)==pack.weaponAliases.end(),"Duplicate weapon alias");
            pack.weaponAliases.push_back(value);
        }
    }
    if(j.contains("magazineAttachPoint"))pack.magazineAttachPoint=key(j.at("magazineAttachPoint"));
    if(j.contains("operatingAttachPoint"))pack.operatingAttachPoint=key(j.at("operatingAttachPoint"));
    if(j.contains("sourceOverride")){pack.overrideMarker=key(j.at("sourceOverride").at("marker"));pack.requiresOverride=j.at("sourceOverride").at("present").get<bool>();}
    if(j.contains("magazineCollections")) {
        const auto& list=j.at("magazineCollections");require(list.is_array()&&list.size()<=32,"Invalid magazine collections");
        for(const auto& item:list) {
            const auto value=key(item);
            require(std::find(pack.magazineCollections.begin(),pack.magazineCollections.end(),value)==pack.magazineCollections.end(),"Duplicate magazine collection");
            pack.magazineCollections.push_back(value);
        }
    }
    for(const auto* field:{"embeddedMagazineReceivers","blockedMods"})if(j.contains(field)) {
        const auto& list=j.at(field);require(list.is_array()&&list.size()<=32,"Invalid conversion selectors");
        auto& out=std::string_view(field)=="blockedMods"?pack.blockedMods:pack.embeddedMagazineReceivers;
        for(const auto& item:list){const auto value=key(item);require(std::find(out.begin(),out.end(),value)==out.end(),"Duplicate conversion selector");out.push_back(value);}
    }
    for(const auto& s:j.at("slots")) {
        ConfigurationSlot slot;slot.name=s.at("name");
        require(slot.name=="Receiver"||slot.name=="Magazine"||slot.name=="OperatingPart","Unexpected mechanism selector");
        require(std::none_of(pack.slots.begin(),pack.slots.end(),[&](const auto& s){return s.name==slot.name;}),"Duplicate mechanism selector");
        for(const auto& r:s.at("records")) {
            const auto value=key(r);
            require(std::find(pack.magazineCollections.begin(),pack.magazineCollections.end(),value)==pack.magazineCollections.end(),"A magazine collection cannot be a physical selector");
            slot.records.push_back(value);
        }
        require(!slot.records.empty()&&slot.records.size()<=128,"Invalid mechanism selector count");pack.slots.push_back(std::move(slot));
    }
    require(pack.slots.size()==(pack.operatingAttachPoint.localId?3:2),"Missing mechanism selectors");
    const auto& entries=j.at("profiles");require(entries.is_array()&&!entries.empty(),"Invalid weapon variants");
    for(const auto& v:entries) {
        SlideVariant variant;variant.receiver=pack.standardReceiver;variant.magazine=key(v.at("magazine"));auto& p=variant.profile;
        p.operatingAttachPoint=pack.operatingAttachPoint;
        if(v.contains("receiver"))variant.receiver=key(v.at("receiver"));
        if(pack.operatingAttachPoint.localId)variant.operatingPart=key(v.at("operatingPart"));
        for(const auto& s:pack.slots){const auto& selected=s.name=="Receiver"?variant.receiver:s.name=="Magazine"?variant.magazine:variant.operatingPart;
            require(std::find(s.records.begin(),s.records.end(),selected)!=s.records.end(),"Variant is outside its selector catalog");}
        require(selectors.emplace(variant.receiver.plugin,variant.receiver.localId,variant.magazine.plugin,variant.magazine.localId,variant.operatingPart.plugin,variant.operatingPart.localId).second,"Duplicate weapon receiver/magazine/operating variant");
        p.weapon=pack.weapon;p.mods={variant.receiver,variant.magazine};p.recipeId=v.at("recipeId");p.animation=v.at("animation");
        const std::string type=j.at("mechanism");
        if(type=="ar15")p.mechanism=Mechanism::ChargingHandle;
        else if(type=="m1a")p.mechanism=Mechanism::OperatingHandle;
        else if(type=="break-action")p.mechanism=Mechanism::BreakAction;
        else if(type=="revolver")p.mechanism=Mechanism::Revolver;
        else if(type=="cell-lever")p.mechanism=Mechanism::CellLever;
        else if(type=="manual-cell")p.mechanism=Mechanism::ManualCell;
        else if(type=="reciprocating-bolt")p.mechanism=Mechanism::ReciprocatingBolt;
        else {require(type=="manual-bolt-action","Unsupported mechanism");p.mechanism=Mechanism::ManualBolt;}
        p.springReturn=p.mechanism!=Mechanism::ManualBolt&&!openingFeedAccess(p.mechanism);p.framePath="Weapon";
        const auto release=v.value("magazineRelease",j.value("magazineRelease",std::string("button")));
        require(release=="button"||release=="manual"||release=="mechanism"||release=="none","Invalid magazine release mode");
        p.magazineRelease=release=="none"?MagazineRelease::None:release=="manual"?MagazineRelease::Manual:release=="mechanism"?MagazineRelease::Mechanism:MagazineRelease::Button;
        p.openBolt=v.value("openBolt",false);p.slapClose=v.value("slapClose",false);
        require(!p.openBolt||p.mechanism==Mechanism::ChargingHandle,"Open-bolt action requires an independent charging handle");
        p.hkSlap=j.value("hkSlap",false);p.lastShotHoldOpen=v.value("lastShotHoldOpen",j.value("lastShotHoldOpen",true));p.singleHandle=j.value("singleHandle",false);
        require(!p.hkSlap||p.mechanism==Mechanism::ChargingHandle,"Locking handle requires independent bolt motion");
        require(!p.singleHandle||p.hkSlap,"A single visible handle requires explicit locking-handle behavior");
        require(!p.openBolt||!p.hkSlap,"Open-bolt sear and HK handle notch cannot share one action");
        p.manualBoltFromReload=j.value("manualBoltFromReload",false);
        require(!p.manualBoltFromReload||p.mechanism==Mechanism::ChargingHandle,"Reload bolt path needs an independent charging handle");
        if(p.mechanism==Mechanism::ManualCell) {
            require(p.magazineRelease==MagazineRelease::Manual&&!p.openBolt&&!p.hkSlap&&!p.slapClose,"Manual cells use direct container exchange");
            require(v.at("tracks").is_array()&&v.at("tracks").empty(),"Manual cells have no operating tracks");
            p.springReturn=false;p.lastShotHoldOpen=false;
            readProfileHands(v,j,p);
            pack.variants.push_back(std::move(variant));
            continue;
        }
        for(const auto& t:v.at("tracks")) {
            Track track;track.name=t.at("name");track.path=track.runtimePath="Weapon/"+track.name;track.record=variant.receiver;track.model=t.at("model");
            if(t.contains("sourcePath")){track.path=t.at("sourcePath");require(!track.path.empty()&&track.path.size()<=1024,"Invalid source part path");}
            if(t.contains("record"))track.record=key(t.at("record"));
            require(!track.name.empty()&&track.name.size()<64&&track.name.find('/')==std::string::npos,"Invalid operating part name");
            track.poses=curves.read(t.at("poses"));
            if(t.contains("grabPoses"))track.grabPoses=curves.read(t.at("grabPoses"));
            if(t.contains("firePoses"))track.firePoses=curves.read(t.at("firePoses"));
            track.payload=t.value("payload",false);
            track.boltFollower=t.value("boltFollower",false);
            if(track.payload){track.runtimePath="Weapon/WeaponMagazine/"+track.name;track.loadedRest=pose(t.at("loadedRest"));track.emptyRest=pose(t.at("emptyRest"));}
            if(t.contains("runtimePath"))track.runtimePath=t.at("runtimePath");
            track.runtimePath=authoredRuntimePath(track.runtimePath,track.path);
            require(validSourcePath(track.runtimePath)&&sourceLeaf(track.runtimePath)==track.name,"Invalid operating native path");
            require(std::none_of(p.tracks.begin(),p.tracks.end(),[&](const auto& previous){return previous.runtimePath==track.runtimePath;}),"Duplicate operating native path");
            if(p.mechanism==Mechanism::ManualBolt){track.opening=curves.read(t.at("opening"));track.closing=curves.read(t.at("closing"));track.firedRest=pose(t.at("firedRest"));}
            p.slideTracks.push_back(static_cast<unsigned>(p.tracks.size()));p.tracks.push_back(std::move(track));
        }
        require(!p.tracks.empty()&&p.tracks.size()<=16,"Invalid operating group size");
        p.frames=static_cast<unsigned>(p.tracks.front().poses.size());p.openFrame=0;p.closedFrame=p.frames-1;p.duration=v.at("duration");
        for(const auto& t:p.tracks)require(t.poses.size()==p.frames,"Mechanism track length mismatch");
        p.slideTrack=v.at("slideTrack");p.boltTrack=v.at("boltTrack");
        require(p.slideTrack<p.tracks.size()&&p.boltTrack<p.tracks.size()&&!p.tracks[p.slideTrack].payload&&!p.tracks[p.boltTrack].payload,"Invalid operating tracks");
        require(p.mechanism!=Mechanism::ChargingHandle||(p.singleHandle?p.slideTrack==p.boltTrack:p.slideTrack!=p.boltTrack),"Charging handle and visible bolt roles disagree");
        require(std::isfinite(p.duration)&&p.duration>0&&p.duration<=120,"Invalid operating duration");
        for(std::size_t i=0;i<p.tracks.size();++i)if(p.tracks[i].boltFollower)
            require(p.mechanism==Mechanism::ChargingHandle&&i!=p.slideTrack&&i!=p.boltTrack&&!p.tracks[i].payload,"Invalid independent bolt follower");
        if(p.springReturn) {
            p.fireCycle=curves.read(v.at("fireCycle"));p.fireDuration=v.at("fireDuration");p.fireOpen=v.at("fireOpen");
            require(std::isfinite(p.fireDuration)&&p.fireDuration>0&&p.fireDuration<=2&&p.fireOpen>0&&p.fireOpen<p.fireCycle.size(),"Invalid native firing cycle");
            p.ejectProgress=.95f;
        }else if(p.mechanism==Mechanism::ManualBolt) {
            p.inputAxis=v.at("inputAxis").get<std::array<float,3>>();p.inputTravel=v.at("inputTravel");p.ejectProgress=v.at("ejectProgress");
            float norm=0;for(auto x:p.inputAxis){require(std::isfinite(x),"Invalid bolt input axis");norm+=x*x;}
            require(std::abs(norm-1)<.001f&&std::isfinite(p.inputTravel)&&p.inputTravel>.01f&&p.inputTravel<100&&p.ejectProgress>0&&p.ejectProgress<=1,"Invalid manual bolt input");
            p.openingProgress=progress(v.at("openingProgress"));p.closingProgress=progress(v.at("closingProgress"));
            for(const auto& t:p.tracks)require(t.opening.size()==p.openingProgress.size()&&t.closing.size()==p.closingProgress.size(),"Incomplete manual bolt curve");
        }
        if(openingFeedAccess(p.mechanism)){p.ejectProgress=.95f;p.lastShotHoldOpen=false;}
        if(p.mechanism==Mechanism::Revolver||p.mechanism==Mechanism::BreakAction) {
            p.fireDuration=v.at("fireDuration");
            require(std::isfinite(p.fireDuration)&&p.fireDuration>0&&p.fireDuration<=120,"Invalid double-action firing duration");
            for(const auto& track:p.tracks)require(track.payload||!track.firePoses.empty(),"Missing double-action follower motion");
        }
        readProfileHands(v,j,p);
        pack.variants.push_back(std::move(variant));
    }
    for(const auto& record:pack.embeddedMagazineReceivers)require(std::any_of(pack.variants.begin(),pack.variants.end(),[&](const auto& v){return v.receiver==record&&v.magazine==record;}),"Embedded magazine has no receiver profile");
    return pack;
}
Pose sampleMechanism(const Profile& p,std::uint32_t track,float pull,bool closing,bool fired,float fireSeconds) {
    if((p.mechanism==Mechanism::Revolver||p.mechanism==Mechanism::BreakAction||
        (p.mechanism==Mechanism::ChargingHandle&&p.tracks.at(track).boltFollower))&&fireSeconds>=0&&!p.tracks.at(track).firePoses.empty()) {
        const auto& curve=p.tracks.at(track).firePoses;
        float index=std::clamp(fireSeconds/p.fireDuration,0.f,1.f)*float(curve.size()-1);
        if(p.openBolt)index=std::fmod(index+float(p.fireOpen)*float(curve.size()-1)/float(p.fireCycle.size()-1),float(curve.size()-1));
        return sample(curve,index);
    }
    if(p.mechanism==Mechanism::Pistol||openingFeedAccess(p.mechanism))return sampleSlide(p,track,pull);
    const auto& t=p.tracks.at(track);pull=std::clamp(pull,0.f,1.f);
    if(p.singleHandle&&track==p.slideTrack)return sampleSlide(p,track,fireSeconds>=0?0.f:pull);
    if(p.mechanism==Mechanism::ManualBolt) {
        if(pull==0&&fired)return t.firedRest;
        return closing?sample(t.closing,p.closingProgress,pull):sample(t.opening,p.openingProgress,pull);
    }
    if(fireSeconds>=0) {
        const float last=float(p.fireCycle.size()-1);
        float sampleIndex=fireSeconds/p.fireDuration*last;
        if(p.openBolt)sampleIndex=std::fmod(sampleIndex+float(p.fireOpen),last);
        const auto bolt=sample(p.fireCycle,sampleIndex);
        if(track==p.boltTrack)return bolt;
        if(p.mechanism==Mechanism::ChargingHandle)return sampleSlide(p,track,0);
        float distance=0,travel=0;
        for(int i=0;i<3;++i){distance+=std::pow(bolt.position[i]-p.fireCycle.front().position[i],2);travel+=std::pow(p.fireCycle[p.fireOpen].position[i]-p.fireCycle.front().position[i],2);}
        return sampleSlide(p,track,travel>1e-8f?std::clamp(std::sqrt(distance/travel),0.f,1.f):0.f);
    }
    if(p.mechanism==Mechanism::ChargingHandle&&track==p.boltTrack&&!p.manualBoltFromReload)return sample(p.fireCycle,float(p.fireCycle.size()-1)+pull*(float(p.fireOpen)-float(p.fireCycle.size()-1)));
    return sampleSlide(p,track,pull);
}
}
