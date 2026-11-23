#include "Profile.h"
#include "OperatingFingers.h"
#include "ProfileTables.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <charconv>
#include <cctype>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <set>
#include <map>
#include <tuple>

namespace diamond {
namespace {
    using Json=nlohmann::json;
    void require(bool condition,const char* message) {if(!condition)throw std::runtime_error(message);}
    std::string text(const Json& value) {
        auto result=value.get<std::string>();
        require(!result.empty()&&result.size()<=1024&&result.find('\0')==std::string::npos,"Invalid profile string");
        return result;
    }
    FormKey form(const Json& value) {
        const auto key=text(value);
        const auto split=key.find(':');
        require(split!=std::string::npos&&split>0&&split+1<key.size(),"Expected plugin:local-form-id");
        FormKey result{key.substr(0,split)};
        require(result.plugin.find_first_of("/\\:")==std::string::npos,"Form plugin must be a filename");
        const auto* first=key.data()+split+1;
        const auto parsed=std::from_chars(first,key.data()+key.size(),result.localId,16);
        require(parsed.ec==std::errc{}&&parsed.ptr==key.data()+key.size()&&result.localId&&result.localId<=0xffffff,"Invalid local form ID");
        std::transform(result.plugin.begin(),result.plugin.end(),result.plugin.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
        return result;
    }
    float number(const Json& value) {
        const auto result=value.get<float>();require(std::isfinite(result),"Non-finite profile value");return result;
    }
    std::uint32_t integer(const Json& value,std::uint32_t maximum) {
        require(value.is_number_unsigned()||value.is_number_integer(),"Expected integer index");
        const auto result=value.get<std::int64_t>();require(result>=0&&result<=maximum,"Profile index out of bounds");
        return static_cast<std::uint32_t>(result);
    }
    template<std::size_t N> std::array<float,N> vector(const Json& value) {
        require(value.is_array()&&value.size()==N,"Incorrect vector length");
        std::array<float,N> result{};for(std::size_t i=0;i<N;++i)result[i]=number(value[i]);return result;
    }
    SharedCurve<Pose> decodePoses(const Json& poses) {
        require(poses.is_array()&&poses.size()>=2&&poses.size()<=8192,"Invalid slide curve");
        std::vector<Pose> result;result.reserve(poses.size());
        for(const auto& pose:poses) {
            const auto values=vector<10>(pose);
            const float length=values[3]*values[3]+values[4]*values[4]+values[5]*values[5]+values[6]*values[6];
            require(std::abs(length-1)<.01f,"Non-unit rotation quaternion");
            require(values[7]>0&&std::abs(values[7]-values[8])<.0001f&&std::abs(values[7]-values[9])<.0001f,"Drive requires positive uniform scale");
            Pose decoded{{values[0],values[1],values[2]},{values[3],values[4],values[5],values[6]},values[7]};
            const auto norm=std::sqrt(length);for(auto& q:decoded.quaternion)q/=norm;
            result.push_back(decoded);
        }
        return result;
    }
    Track decodeTrack(const Json& data,const Profile& profile,SharedCurve<Pose> poses) {
        const auto& anchor=data.at("anchor");
        require(anchor.at("kind")=="animated-part","Only animated-part tracks are supported");
        Track track{form(anchor.at("record")),text(anchor.at("model")),text(anchor.at("path")),text(anchor.at("name"))};
        require(track.name.size()<64,"Part name exceeds ROCK source-name capacity");
        require(track.record==profile.weapon||std::find(profile.mods.begin(),profile.mods.end(),track.record)!=profile.mods.end(),"Track mod missing from source configuration");
        require(poses.size()==profile.frames,"Track frame count mismatch");
        track.poses=std::move(poses);
        return track;
    }
}
namespace {
std::string readProfile(const std::filesystem::path& path) {
    const auto size=std::filesystem::file_size(path);
    require(size>0,"Profile is empty");
    std::ifstream file(path,std::ios::binary);
    std::string bytes(static_cast<std::size_t>(size),'\0');
    require(static_cast<bool>(file.read(bytes.data(),static_cast<std::streamsize>(size))),"Could not read complete profile");
    return bytes;
}
}
SlidePack loadSlidePack(const std::filesystem::path& path) {return parseSlidePack(readProfile(path));}
SlidePack parseSlidePack(std::string_view bytes) {
    require(!bytes.empty(),"Slide pack is empty");
    const auto root=Json::parse(bytes);
    if(root.at("format")=="diamond-configured-pack") {
        require(root.at("version")==1&&root.at("groups").is_array()&&!root.at("groups").empty(),"Invalid configured behavior pack");
        SlidePack combined;std::map<std::size_t,SlideVariant> ordered;
        bool first=true;
        for(const auto& group:root.at("groups")) {
            const auto& document=group.at("document");
            require(document.at("format")!="diamond-configured-pack","Nested configured packs are not allowed");
            auto pack=parseSlidePack(document.dump());
            const auto& indices=group.at("indices");require(indices.size()==pack.variants.size(),"Configured selector count differs");
            if(first){combined=pack;combined.variants.clear();first=false;}
            else {
                require(pack.weapon==combined.weapon,"Configured behavior belongs to another weapon");
                if(!combined.operatingAttachPoint.localId)combined.operatingAttachPoint=pack.operatingAttachPoint;
                for(const auto& key:pack.embeddedMagazineReceivers)
                    if(std::find(combined.embeddedMagazineReceivers.begin(),combined.embeddedMagazineReceivers.end(),key)==combined.embeddedMagazineReceivers.end())combined.embeddedMagazineReceivers.push_back(key);
                for(const auto& slot:pack.slots) {
                    auto found=std::find_if(combined.slots.begin(),combined.slots.end(),[&](const auto& s){return s.name==slot.name;});
                    if(found==combined.slots.end())combined.slots.push_back(slot);
                    else for(const auto& key:slot.records)if(std::find(found->records.begin(),found->records.end(),key)==found->records.end())found->records.push_back(key);
                }
            }
            for(std::size_t i=0;i<pack.variants.size();++i) {
                require(indices[i].is_number_unsigned(),"Invalid configured selector index");
                require(ordered.emplace(indices[i].get<std::size_t>(),std::move(pack.variants[i])).second,"Duplicate configured selector index");
            }
        }
        std::set<std::tuple<std::string,std::uint32_t,std::string,std::uint32_t,std::string,std::uint32_t>> selectors;
        for(auto& [index,variant]:ordered) {
            require(index==combined.variants.size(),"Missing configured selector index");
            require(selectors.emplace(variant.receiver.plugin,variant.receiver.localId,variant.magazine.plugin,variant.magazine.localId,variant.operatingPart.plugin,variant.operatingPart.localId).second,"Duplicate configured selector");
            combined.variants.push_back(std::move(variant));
        }
        return combined;
    }
    if(root.at("format")=="diamond-weapon-pack")return parseWeaponPack(bytes);
    require(root.at("format")=="diamond-pistol-pack"&&(root.at("version")==1||root.at("version")==2),"Expected native pistol pack");
    CurveTable curves(root,decodePoses);
    std::set<std::tuple<std::string,std::uint32_t,std::string,std::uint32_t>> selectors;
    SlidePack pack;pack.weapon=form(root.at("weapon"));
    pack.standardReceiver=form(root.at("standardReceiver"));/* "strictReceiver" in older packs is ignored (owner, 2026-10-08). */pack.magazineAttachPoint=form(root.at("magazineAttachPoint"));
    const auto& slots=root.at("slots");require(slots.is_array()&&!slots.empty()&&slots.size()<=64,"Invalid slot catalog");
    std::vector<FormKey> catalog;
    for(const auto& slot:slots) {
        ConfigurationSlot decoded;decoded.name=text(slot.at("name"));
        const auto& records=slot.at("records");require(records.is_array()&&!records.empty()&&records.size()<=64,"Invalid slot records");
        for(const auto& record:records) {
            auto key=form(record);require(std::find(catalog.begin(),catalog.end(),key)==catalog.end(),"Duplicate configuration record");
            catalog.push_back(key);decoded.records.push_back(std::move(key));
        }
        pack.slots.push_back(std::move(decoded));
    }
    const auto receiver=std::find_if(pack.slots.begin(),pack.slots.end(),[](const auto& s){return s.name=="Receiver";});
    const auto magazine=std::find_if(pack.slots.begin(),pack.slots.end(),[](const auto& s){return s.name=="Magazine";});
    require(receiver!=pack.slots.end()&&magazine!=pack.slots.end(),"Missing receiver/magazine selectors");
    require(std::count_if(pack.slots.begin(),pack.slots.end(),[](const auto& s){return s.name=="Receiver";})==1&&
        std::count_if(pack.slots.begin(),pack.slots.end(),[](const auto& s){return s.name=="Magazine";})==1,"Ambiguous receiver/magazine slots");
    const auto& variants=root.at("profiles");
    require(variants.is_array()&&!variants.empty(),"Empty receiver/magazine matrix");
    for(const auto& data:variants) {
        require(data.at("format")=="reload-maker-slide-profile"&&data.at("version")==1&&data.at("space")=="weapon-local","Invalid slide profile format/space");
        SlideVariant variant;variant.receiver=form(data.at("receiver"));variant.magazine=form(data.at("magazine"));
        require(std::find(receiver->records.begin(),receiver->records.end(),variant.receiver)!=receiver->records.end()&&
            std::find(magazine->records.begin(),magazine->records.end(),variant.magazine)!=magazine->records.end(),"Unknown variant selector");
        require(selectors.emplace(variant.receiver.plugin,variant.receiver.localId,variant.magazine.plugin,variant.magazine.localId).second,"Duplicate variant selector");
        auto& p=variant.profile;p.slapClose=data.value("slapClose",false);const auto& source=data.at("source");p.weapon=form(source.at("weaponRecord"));
        require(p.weapon==pack.weapon,"Mismatched weapon in slide pack");p.recipeId=text(data.at("recipeId"));
        p.animation=text(source.at("animation"));
        const auto& mods=source.at("mods");require(mods.is_array()&&!mods.empty()&&mods.size()<=64,"Invalid profile mod list");
        for(const auto& mod:mods){auto key=form(mod.at("record"));require(std::find(catalog.begin(),catalog.end(),key)!=catalog.end()&&std::find(p.mods.begin(),p.mods.end(),key)==p.mods.end(),"Unknown/duplicate profile mod");p.mods.push_back(std::move(key));}
        for(const auto& key:{variant.receiver,variant.magazine})require(std::find(p.mods.begin(),p.mods.end(),key)!=p.mods.end(),"Selector absent from sampled configuration");
        p.frames=integer(data.at("frames"),8192);require(p.frames>=2,"Insufficient stroke samples");
        const auto first=integer(data.at("sourceFirstFrame"),8192),last=integer(data.at("sourceLastFrame"),8192),sourceFrames=integer(data.at("sourceFrames"),8193);
        require(last>=first&&last<sourceFrames&&last-first+1==p.frames,"Incomplete source stroke");
        p.openFrame=integer(data.at("openFrame"),p.frames-1);p.closedFrame=integer(data.at("closedFrame"),p.frames-1);
        require(p.openFrame==0&&p.closedFrame==p.frames-1,"Invalid stroke endpoints");
        p.duration=number(data.at("duration"));require(p.duration>0&&p.duration<=120,"Invalid stroke duration");
        p.springReturn=data.at("springReturn").get<bool>();require(p.springReturn,"Slide return is disabled");
        p.framePath=text(data.at("framePath"));require(p.framePath=="Weapon","Expected native Weapon coordinate frame");
        const auto& tracks=data.at("tracks");require(tracks.is_array()&&!tracks.empty()&&tracks.size()<=64,"Invalid follower group");
        for(const auto& track:tracks) {
            auto decoded=decodeTrack(track,p,curves.read(track.at("poses")));decoded.runtimePath=text(track.at("runtimePath"));
            require(decoded.runtimePath.starts_with(p.framePath+"/")&&decoded.runtimePath.ends_with("/"+decoded.name),"Invalid native rig path");
            require(decoded.record==variant.receiver||decoded.record==variant.magazine,"Unsupported motion owner");
            require(std::none_of(p.tracks.begin(),p.tracks.end(),[&](const auto& t){return t.runtimePath==decoded.runtimePath;}),"Duplicate native follower");
            p.slideTracks.push_back(static_cast<std::uint32_t>(p.tracks.size()));p.tracks.push_back(std::move(decoded));
        }
        p.slideTrack=integer(data.at("slideTrack"),static_cast<std::uint32_t>(p.tracks.size()-1));
        const auto& slide=p.tracks[p.slideTrack];float travel=0;
        for(int i=0;i<3;++i){const auto d=slide.poses.front().position[i]-slide.poses.back().position[i];travel+=d*d;}
        require(travel>.0001f,"No authored slide travel");readProfileHands(data,root,p);pack.variants.push_back(std::move(variant));
    }
    return pack;
}
Pose sampleGrabPose(const Profile& profile,std::uint32_t track,float pull) {
    const auto& poses=profile.tracks[track].grabPoses;
    const float f=std::clamp(pull,0.f,1.f)*(poses.size()-1);
    const auto a=static_cast<std::size_t>(f),b=std::min(a+1,poses.size()-1);
    return interpolate(poses[a],poses[b],f-static_cast<float>(a));
}
Pose sampleSlide(const Profile& profile,std::uint32_t track,float pull) {
    require(track<profile.tracks.size()&&std::isfinite(pull),"Invalid slide sample");
    const auto frame=static_cast<float>(profile.closedFrame)+std::clamp(pull,0.f,1.f)*
        (static_cast<float>(profile.openFrame)-static_cast<float>(profile.closedFrame));
    const auto index=static_cast<std::size_t>(std::floor(frame));
    const auto next=std::min(index+1,static_cast<std::size_t>(profile.frames-1));
    const auto weight=frame-static_cast<float>(index);
    return interpolate(profile.tracks[track].poses[index],profile.tracks[track].poses[next],weight);
}
Pose interpolate(const Pose& a,const Pose& b,float weight) {
    Pose result;
    for(std::size_t i=0;i<3;++i)result.position[i]=a.position[i]+weight*(b.position[i]-a.position[i]);
    result.scale=a.scale+weight*(b.scale-a.scale);
    float dot=0;for(std::size_t i=0;i<4;++i)dot+=a.quaternion[i]*b.quaternion[i];
    const float sign=dot<0?-1.f:1.f;dot=std::clamp(std::abs(dot),0.f,1.f);
    float first=1-weight,second=weight;
    if(dot<.9995f){const auto theta=std::acos(dot);first=std::sin((1-weight)*theta)/std::sin(theta);second=std::sin(weight*theta)/std::sin(theta);}
    float norm=0;
    for(std::size_t i=0;i<4;++i){result.quaternion[i]=first*a.quaternion[i]+second*sign*b.quaternion[i];norm+=result.quaternion[i]*result.quaternion[i];}
    norm=std::sqrt(norm);for(auto& q:result.quaternion)q/=norm;
    return result;
}
Pose swing(const Pose& a,const Pose& b,float weight) {
    using Quaternion=std::array<float,4>;using Vector=std::array<float,3>;
    const auto multiply=[](const Quaternion& p,const Quaternion& q){
        return Quaternion{p[3]*q[0]+p[0]*q[3]+p[1]*q[2]-p[2]*q[1],p[3]*q[1]-p[0]*q[2]+p[1]*q[3]+p[2]*q[0],
            p[3]*q[2]+p[0]*q[1]-p[1]*q[0]+p[2]*q[3],p[3]*q[3]-p[0]*q[0]-p[1]*q[1]-p[2]*q[2]};
    };
    const auto cross=[](const Vector& p,const Vector& q){return Vector{p[1]*q[2]-p[2]*q[1],p[2]*q[0]-p[0]*q[2],p[0]*q[1]-p[1]*q[0]};};
    const auto rotate=[&](const Quaternion& q,const Vector& v){
        const Vector axis{q[0],q[1],q[2]};auto t=cross(axis,v);for(auto& value:t)value*=2;const auto u=cross(axis,t);
        return Vector{v[0]+q[3]*t[0]+u[0],v[1]+q[3]*t[1]+u[1],v[2]+q[3]*t[2]+u[2]};
    };
    auto turn=multiply(b.quaternion,{-a.quaternion[0],-a.quaternion[1],-a.quaternion[2],a.quaternion[3]});
    if(turn[3]<0)for(auto& value:turn)value=-value;
    const float sine=std::sqrt(turn[0]*turn[0]+turn[1]*turn[1]+turn[2]*turn[2]);
    if(sine<1e-4f)return interpolate(a,b,weight);
    const Vector axis{turn[0]/sine,turn[1]/sine,turn[2]/sine};
    const float angle=2*std::atan2(sine,turn[3]);
    // b.position = turn(a.position) + shift. The part of shift along the axis
    // is the slide; the rest fixes the axis in space at centre.
    const auto turned=rotate(turn,a.position);
    Vector across;float along=0;
    for(int i=0;i<3;++i){across[i]=b.position[i]-turned[i];along+=across[i]*axis[i];}
    for(int i=0;i<3;++i)across[i]-=along*axis[i];
    const auto side=cross(axis,across);const float cotangent=1/std::tan(angle/2);
    Vector arm;for(int i=0;i<3;++i)arm[i]=a.position[i]-.5f*(across[i]+cotangent*side[i]);
    const float half=weight*angle/2,part=std::sin(half);
    const Quaternion partial{part*axis[0],part*axis[1],part*axis[2],std::cos(half)};
    const auto swung=rotate(partial,arm);
    Pose result;result.scale=a.scale+weight*(b.scale-a.scale);result.quaternion=multiply(partial,a.quaternion);
    for(int i=0;i<3;++i)result.position[i]=a.position[i]-arm[i]+swung[i]+weight*along*axis[i];
    return result;
}
}
