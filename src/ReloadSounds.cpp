#include "ReloadSounds.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <set>
#include <cmath>
#include <charconv>
#include <stdexcept>
#include <algorithm>
#include <cctype>

namespace diamond {
namespace {
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
FormKey form(const std::string& s){
    const auto colon=s.find(':');require(colon!=std::string::npos&&colon>4&&s.size()-colon-1==6&&s.find_first_of("/\\") ==std::string::npos,"Invalid sound form identity");
    FormKey result{s.substr(0,colon),0};std::transform(result.plugin.begin(),result.plugin.end(),result.plugin.begin(),[](unsigned char c){return char(std::tolower(c));});const auto [end,error]=std::from_chars(s.data()+colon+1,s.data()+s.size(),result.localId,16);
    require(error==std::errc{}&&end==s.data()+s.size()&&result.localId,"Invalid sound form ID");return result;
}
SoundTrigger trigger(const std::string& value){
    constexpr std::array<std::string_view,9> names{"opening","closing","extraction","insertion","magazine_release","magazine_seated","magazine_grab","dry_fire","bolt_release"};
    for(std::size_t i=0;i<names.size();++i)if(value==names[i])return static_cast<SoundTrigger>(i);
    throw std::runtime_error("Unsupported physical sound trigger");
}
}
std::vector<SoundProfile> loadSounds(const std::filesystem::path& path){
    const auto size=std::filesystem::file_size(path);require(size>0,"Sound pack is empty");
    std::ifstream file(path,std::ios::binary);std::string bytes(static_cast<std::size_t>(size),'\0');
    require(static_cast<bool>(file.read(bytes.data(),static_cast<std::streamsize>(size))),"Incomplete sound pack");return parseSounds(bytes);
}
std::vector<SoundProfile> parseSounds(std::string_view bytes){
    require(!bytes.empty(),"Sound pack is empty");const auto j=nlohmann::json::parse(bytes);
    require(j.at("format")=="diamond-sound-pack"&&j.at("version")==1,"Unsupported sound pack");
    const auto& profiles=j.at("profiles");require(profiles.is_array()&&!profiles.empty()&&profiles.size()<=64,"Invalid sound profile count");
    std::vector<SoundProfile> result;std::set<std::pair<std::string,std::uint32_t>> magazines;
    for(const auto& value:profiles){
        require(value.at("format")=="reload-maker-sound-profile"&&value.at("version")==1&&value.at("collisionPolicy")=="native-material-impacts","Unsupported sound profile");
        SoundProfile p;p.weapon=form(value.at("weapon").get<std::string>());p.magazine=form(value.at("magazine").get<std::string>());p.animation=value.at("animation").get<std::string>();
        require(!p.animation.empty()&&p.animation.size()<=1024,"Invalid sound animation source");
        require(magazines.emplace(p.magazine.plugin,p.magazine.localId).second,"Duplicate magazine sound profile");
        const auto& cues=value.at("cues");require(cues.is_array()&&cues.size()<=64,"Too many sound cues");std::set<std::string> ids;
        for(const auto& v:cues){SoundCue c;c.id=v.at("id").get<std::string>();c.trigger=trigger(v.at("trigger").get<std::string>());c.enabled=v.at("enabled").get<bool>();
            c.progress=v.at("progress").get<float>();c.gain=v.at("gain").get<float>();
            require(!c.id.empty()&&c.id.size()<=128&&ids.insert(c.id).second&&std::isfinite(c.progress)&&c.progress>=0&&c.progress<=1&&std::isfinite(c.gain)&&c.gain>=0&&c.gain<=2,"Invalid sound cue values");
            const auto record=v.at("record").get<std::string>();if(!record.empty())c.descriptor=form(record);
            require(!c.enabled||c.descriptor.localId,"Enabled cue has no descriptor");p.cues.push_back(std::move(c));
        }
        applyMissingSoundDefaults(p);
        result.push_back(std::move(p));
    }
    return result;
}
void applyMissingSoundDefaults(SoundProfile& p) {
    // Assigned but disabled cues are intentional mutes. Blank old slots are
    // missing authoring, and receive the same defaults as newly made weapons.
    const auto assigned=[&](SoundTrigger trigger){return std::find_if(p.cues.begin(),p.cues.end(),[&](const auto& c){return c.trigger==trigger&&c.descriptor.localId;});};
    const auto fill=[&](SoundTrigger trigger,const char* id,float progress,std::uint32_t localId){
        if(assigned(trigger)!=p.cues.end())return;
        SoundCue cue;cue.id=id;cue.trigger=trigger;cue.progress=progress;cue.enabled=true;cue.descriptor={"fallout4.esm",localId};
        if(trigger==SoundTrigger::Closing){const auto release=assigned(SoundTrigger::BoltRelease);if(release!=p.cues.end()){cue.descriptor=release->descriptor;cue.enabled=release->enabled;cue.gain=release->gain;}}
        const auto blank=std::find_if(p.cues.begin(),p.cues.end(),[&](const auto& c){return c.trigger==trigger&&!c.descriptor.localId;});
        if(blank!=p.cues.end()){cue.id=blank->id;*blank=std::move(cue);}
        else if(p.cues.size()<64)p.cues.push_back(std::move(cue));
    };
    // Fallout4.esm: rifle dry fire, combat-rifle bolt open / close.
    fill(SoundTrigger::DryFire,"default-dry",0,0x1dacd);
    fill(SoundTrigger::Opening,"default-pull",.035f,0xc7d67);
    fill(SoundTrigger::Closing,"default-forward",.975f,0xc7d68);
}
void validateSoundCoverage(const SlidePack& pack,std::span<const SoundProfile> profiles) {
    for(const auto& p:profiles){
        require(p.weapon==pack.weapon,"Sound profile belongs to a different weapon");
        require(std::any_of(pack.variants.begin(),pack.variants.end(),[&](const auto& v){return v.magazine==p.magazine;}),"Sound profile magazine is unsupported");
        require(std::count_if(profiles.begin(),profiles.end(),[&](const auto& v){return v.magazine==p.magazine;})==1,"Duplicate magazine sound profile");
    }
    for(const auto& v:pack.variants)require(std::any_of(profiles.begin(),profiles.end(),[&](const auto& p){return p.magazine==v.magazine;}),"Missing magazine sound profile");
}
bool SoundCueGate::cross(std::size_t i,const SoundCue& c,float before,float after) noexcept {
    if(i>=fired_.size()||!c.enabled||!std::isfinite(before)||!std::isfinite(after))return false;
    const bool reverse=c.trigger==SoundTrigger::Closing;
    const float a=reverse?1-before:before,b=reverse?1-after:after,t=reverse?1-c.progress:c.progress;
    if(b<a&&(b<t-.04f||(t<.04f&&b<=.0001f)))fired_[i]=false;
    if(!fired_[i]&&b>a+.00001f&&a<=t&&b>=t){fired_[i]=true;return true;}return false;
}
}
