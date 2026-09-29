#include "Profile.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <charconv>
#include <cctype>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace diamond {
namespace {
    using Json=nlohmann::json;
    constexpr std::size_t maximumBytes=16*1024*1024;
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
    std::vector<std::uint32_t> group(const Json& values,const Profile& profile) {
        require(values.is_array()&&!values.empty()&&values.size()<=profile.tracks.size(),"Missing/oversized part group");
        std::vector<std::uint32_t> result;
        for(const auto& item:values) {
            const auto index=integer(item.at("track"),static_cast<std::uint32_t>(profile.tracks.size()-1));
            require(std::find(result.begin(),result.end(),index)==result.end(),"Duplicate part in group");
            const auto& track=profile.tracks[index];
            require(form(item.at("record"))==track.record&&text(item.at("name"))==track.name&&
                text(item.at("path"))==track.path&&text(item.at("model"))==track.model,"Group identity disagrees with recipe track");
            result.push_back(index);
        }
        return result;
    }
}
Profile parseProfile(std::string_view bytes) {
    require(!bytes.empty()&&bytes.size()<=maximumBytes,"Profile exceeds 16 MiB or is empty");
    const auto root=Json::parse(bytes);
    require(root.at("format")=="reload-maker-simulation"&&root.at("version")==1,"Expected Reload Maker simulation export version 1");
    const auto& recipe=root.at("sourceRecipe");
    require(recipe.at("format")=="reload-maker-reload-recipe"&&recipe.at("version")==1&&recipe.at("space")=="weapon-local","Unsupported recipe format/space");
    Profile profile;
    profile.recipeId=text(root.at("recipeId"));
    require(profile.recipeId==text(recipe.at("id")),"Recipe ID mismatch");
    profile.weapon=form(recipe.at("source").at("weaponRecord"));
    require(profile.weapon==FormKey{"glock19x.esp",0xf9b},"This prototype admits only Glock19x.esp:000f9b");
    profile.animation=text(recipe.at("source").at("animation"));
    profile.animationHash=text(recipe.at("source").at("animationSha256"));
    require(profile.animationHash.size()==64&&profile.animationHash.find_first_not_of("0123456789abcdefABCDEF")==std::string::npos,"Invalid animation SHA-256");
    profile.frames=integer(recipe.at("frames"),8192);require(profile.frames>=2,"Insufficient recipe frames");
    profile.duration=number(recipe.at("duration"));require(profile.duration>0&&profile.duration<=120,"Invalid recipe duration");
    const auto& mods=recipe.at("source").at("mods");
    require(mods.is_array()&&!mods.empty()&&mods.size()<=64,"Invalid source mod list");
    for(const auto& mod:mods) {
        auto key=form(mod.at("record"));
        require(std::find(profile.mods.begin(),profile.mods.end(),key)==profile.mods.end(),"Duplicate source mod");
        profile.mods.push_back(std::move(key));
    }
    const auto& tracks=recipe.at("tracks");
    require(tracks.is_array()&&!tracks.empty()&&tracks.size()<=64,"Invalid track count");
    for(const auto& data:tracks) {
        const auto& anchor=data.at("anchor");
        require(anchor.at("kind")=="animated-part","Only animated-part tracks are supported");
        Track track{form(anchor.at("record")),text(anchor.at("model")),text(anchor.at("path")),text(anchor.at("name"))};
        require(track.name.size()<64,"Part name exceeds ROCK source-name capacity");
        require(track.record==profile.weapon||std::find(profile.mods.begin(),profile.mods.end(),track.record)!=profile.mods.end(),"Track mod missing from source configuration");
        const auto& poses=data.at("poses");require(poses.is_array()&&poses.size()==profile.frames,"Track frame count mismatch");
        for(const auto& pose:poses) {
            const auto values=vector<10>(pose);
            const float length=values[3]*values[3]+values[4]*values[4]+values[5]*values[5]+values[6]*values[6];
            require(std::abs(length-1)<.01f,"Non-unit rotation quaternion");
            require(values[7]>0&&std::abs(values[7]-values[8])<.0001f&&std::abs(values[7]-values[9])<.0001f,"Drive requires positive uniform scale");
            Pose decoded{{values[0],values[1],values[2]},{values[3],values[4],values[5],values[6]},values[7]};
            const auto norm=std::sqrt(length);for(auto& q:decoded.quaternion)q/=norm;
            track.poses.push_back(decoded);
        }
        profile.tracks.push_back(std::move(track));
    }
    profile.openFrame=integer(root.at("openFrame"),profile.frames-1);
    profile.closedFrame=integer(root.at("closedFrame"),profile.frames-1);
    require(profile.openFrame!=profile.closedFrame,"Open and closed frames are identical");
    profile.slideTrack=integer(root.at("slideTrack"),static_cast<std::uint32_t>(profile.tracks.size()-1));
    profile.magazineTrack=integer(root.at("magazineTrack"),static_cast<std::uint32_t>(profile.tracks.size()-1));
    profile.slideTracks=group(root.at("slideTracks"),profile);
    profile.magazineTracks=group(root.at("magazineTracks"),profile);
    require(std::find(profile.slideTracks.begin(),profile.slideTracks.end(),profile.slideTrack)!=profile.slideTracks.end(),"Slide driver missing from group");
    require(std::find(profile.magazineTracks.begin(),profile.magazineTracks.end(),profile.magazineTrack)!=profile.magazineTracks.end(),"Magazine driver missing from group");
    profile.springReturn=root.at("springReturn").get<bool>();
    const auto& rail=root.at("magazineInteraction");
    require(rail.at("version")==1,"Unsupported magazine interaction version");
    profile.rail.outward=vector<3>(rail.at("outwardInWeapon"));
    profile.rail.handle=vector<3>(rail.at("handleInWeapon"));
    float length=0;for(float v:profile.rail.outward)length+=v*v;
    require(std::abs(length-1)<.01f,"Magazine rail direction must be unit length");
    profile.rail.travel=number(rail.at("travel"));
    profile.rail.captureRadius=number(rail.at("captureRadius"));
    profile.rail.releaseMargin=number(rail.at("releaseMargin"));
    profile.rail.animationSeconds=number(rail.at("animationSeconds"));
    require(profile.rail.travel>0&&profile.rail.captureRadius>0&&profile.rail.releaseMargin>=0&&profile.rail.animationSeconds>0,"Invalid magazine rail geometry/timing");
    profile.rail.emptyTrack=integer(rail.at("emptyTrack"),static_cast<std::uint32_t>(profile.tracks.size()-1));
    profile.rail.fullTrack=integer(rail.at("fullTrack"),static_cast<std::uint32_t>(profile.tracks.size()-1));
    // The original v1 export predates the redundant sharedBody field. The
    // authoring implementation defines it by equality of these exact tracks.
    profile.rail.sharedBody=profile.rail.emptyTrack==profile.rail.fullTrack;
    if(rail.contains("sharedBody"))require(rail.at("sharedBody").get<bool>()==profile.rail.sharedBody,"Inconsistent shared magazine body");
    for(auto index:{profile.rail.emptyTrack,profile.rail.fullTrack})
        require(std::find(profile.magazineTracks.begin(),profile.magazineTracks.end(),index)!=profile.magazineTracks.end(),"Magazine presentation track missing from group");
    const auto& primary=profile.tracks[profile.slideTrack];
    float travelSquared=0;
    for(std::size_t i=0;i<3;++i){const auto delta=primary.poses[profile.openFrame].position[i]-primary.poses[profile.closedFrame].position[i];travelSquared+=delta*delta;}
    require(travelSquared>.0001f,"Slide has no authored travel");
    return profile;
}
Profile loadProfile(const std::filesystem::path& path) {
    const auto size=std::filesystem::file_size(path);
    require(size>0&&size<=maximumBytes,"Profile exceeds 16 MiB or is empty");
    std::ifstream file(path,std::ios::binary);
    std::string bytes(static_cast<std::size_t>(size),'\0');
    require(static_cast<bool>(file.read(bytes.data(),static_cast<std::streamsize>(size))),"Could not read complete profile");
    return parseProfile(bytes);
}
Pose sampleSlide(const Profile& profile,std::uint32_t track,float pull) {
    require(track<profile.tracks.size()&&std::isfinite(pull),"Invalid slide sample");
    const auto frame=static_cast<float>(profile.closedFrame)+std::clamp(pull,0.f,1.f)*
        (static_cast<float>(profile.openFrame)-static_cast<float>(profile.closedFrame));
    const auto index=static_cast<std::size_t>(std::floor(frame));
    const auto next=std::min(index+1,static_cast<std::size_t>(profile.frames-1));
    const auto weight=frame-static_cast<float>(index);
    const auto& a=profile.tracks[track].poses[index];const auto& b=profile.tracks[track].poses[next];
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
}
