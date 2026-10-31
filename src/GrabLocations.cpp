#include "GrabLocations.h"
#include <ROCK/WeaponPartsV1_3.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <charconv>
#include <cctype>
#include <cmath>
#include <fstream>
#include <set>
#include <stdexcept>

namespace diamond {
namespace {
using Json=nlohmann::json;
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
std::string normalized(std::string value) {
    for(auto& c:value)c=c=='\\'?'/':static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return value;
}
std::string text(const Json& j,std::size_t limit=1024) {
    const auto s=j.get<std::string>();
    require(!s.empty()&&s.size()<=limit&&s.find('\0')==std::string::npos,"Invalid grab-location string");return s;
}
std::uint32_t integer(const Json& j,std::uint32_t max) {
    require(j.is_number_integer(),"Expected grab-location integer");const auto n=j.get<std::int64_t>();
    require(n>=0&&n<=max,"Grab-location integer out of range");return static_cast<std::uint32_t>(n);
}
bool uuid(std::string_view id) {
    if(id.size()!=36)return false;
    for(std::size_t i=0;i<id.size();++i){if(i==8||i==13||i==18||i==23){if(id[i]!='-')return false;}else if(!std::isxdigit(static_cast<unsigned char>(id[i])))return false;}
    return id!="00000000-0000-0000-0000-000000000000";
}
std::string_view group(Mechanism m) {
    switch(m){case Mechanism::ManualCell:return {};case Mechanism::Pistol:return "slide";case Mechanism::ChargingHandle:return "charging_handle";
    case Mechanism::BreakAction:return "hinge";case Mechanism::Revolver:return "cylinder";case Mechanism::CellLever:return "cell_lever";case Mechanism::OperatingHandle:return "operating_handle";case Mechanism::ManualBolt:case Mechanism::ReciprocatingBolt:return "bolt";}return {};
}
}
std::vector<GrabLocations> parseGrabLocations(std::string_view bytes) {
    require(!bytes.empty(),"Grab locations are empty");
    const auto j=Json::parse(bytes);
    require(j.at("format")=="diamond-grab-locations"&&j.at("version")==1,"Unsupported grab-location catalog");
    const auto& records=j.at("locations");require(records.is_array()&&records.size()<=128,"Invalid grab-location catalog size");
    std::vector<GrabLocations> out;std::set<std::string> sources;
    for(const auto& record:records) {
        require(record.at("format")=="reload-maker-grab-locations"&&record.at("version")==1&&record.at("selection")=="points-only","Unsupported authored grab locations");
        GrabLocations g;const auto key=normalized(text(record.at("weapon"),255));const auto colon=key.find(':');
        require(colon!=std::string::npos&&colon>0&&key.size()-colon==7,"Invalid grab-location weapon");
        g.weapon.plugin=key.substr(0,colon);require(g.weapon.plugin.find('/')==std::string::npos,"Invalid grab-location plugin");
        const auto parsed=std::from_chars(key.data()+colon+1,key.data()+key.size(),g.weapon.localId,16);
        require(parsed.ec==std::errc{}&&parsed.ptr==key.data()+key.size()&&g.weapon.localId,"Invalid grab-location form");
        g.group=text(record.at("group"),32);g.model=normalized(text(record.at("sourceModel")));
        g.path=normalized(text(record.at("sourcePath")));g.name=text(record.at("sourceName"),63);
        require(g.group=="slide"||g.group=="charging_handle"||g.group=="operating_handle"||g.group=="bolt"||g.group=="cell_lever"||g.group=="cylinder"||g.group=="hinge","Invalid operating group");
        if(record.contains("inputTrack"))(void)integer(record.at("inputTrack"),4095);
        require(sources.insert(key+"|"+g.group+"|"+g.model+"|"+g.path).second,"Duplicate grab-location source");
        const auto& points=record.at("points");require(points.is_array()&&points.size()<=rock::api::weaponparts::v1_3::kMaxGrabPoints,"Too many grab locations");
        std::set<std::string> ids;
        for(const auto& point:points) {
            Profile::GrabPoint p;p.id=normalized(text(point.at("id"),36));p.name=text(point.at("name"),128);
            require(uuid(p.id)&&ids.insert(p.id).second,"Invalid/duplicate grab-location ID");
            const auto& xyz=point.at("pointInSource");require(xyz.is_array()&&xyz.size()==3,"Expected source-local XYZ");
            for(std::size_t i=0;i<3;++i){require(xyz[i].is_number(),"Invalid source-local coordinate");p.position[i]=xyz[i].get<float>();require(std::isfinite(p.position[i])&&std::abs(p.position[i])<=10000,"Invalid source-local coordinate");}
            require(point.at("radiusGame").is_number(),"Invalid grab radius");p.radius=point.at("radiusGame").get<float>();
            p.hands=integer(point.at("handMask"),3);
            require(std::isfinite(p.radius)&&p.radius>0&&p.radius<=64&&p.hands,"Invalid grab radius or hand mask");
            g.points.push_back(std::move(p));
        }
        out.push_back(std::move(g));
    }
    return out;
}
std::vector<GrabLocations> loadGrabLocations(const std::filesystem::path& path) {
    const auto size=std::filesystem::file_size(path);require(size>0,"Invalid grab-location file size");
    std::ifstream input(path,std::ios::binary);std::string bytes(static_cast<std::size_t>(size),'\0');
    require(static_cast<bool>(input.read(bytes.data(),static_cast<std::streamsize>(size))),"Could not read grab locations");return parseGrabLocations(bytes);
}
bool matchesGrabSource(const SlidePack& pack,const GrabLocations& g) {
    if(g.weapon!=pack.weapon)return false;
    return std::any_of(pack.variants.begin(),pack.variants.end(),[&](const auto& v){const auto& p=v.profile;if(p.mechanism==Mechanism::ManualCell)return false;const auto& input=p.tracks.at(p.slideTrack);
        return g.group==group(p.mechanism)&&g.model==normalized(input.model)&&g.path==normalized(input.path)&&g.name==input.name;});
}
std::size_t applyGrabLocations(SlidePack& pack,std::span<const GrabLocations> records) {
    std::size_t total=0;
    // Validate every match before changing any variant.
    for(const auto& g:records)if(g.weapon==pack.weapon) {
        std::size_t matched=0;
        for(const auto& v:pack.variants) {
            if(v.profile.mechanism==Mechanism::ManualCell)continue;
            const auto& p=v.profile;require(g.group==group(p.mechanism),"Grab group does not match weapon mechanism");
            const auto& input=p.tracks.at(p.slideTrack);
            if(g.model==normalized(input.model)&&g.path==normalized(input.path)&&g.name==input.name)++matched;
        }
        require(matched>0,"Authored grab source does not match any operating input part");total+=matched;
    }
    for(auto& v:pack.variants) {
        if(v.profile.mechanism==Mechanism::ManualCell){v.profile.grabPoints.reset();continue;}
        auto& p=v.profile;const auto& input=p.tracks.at(p.slideTrack);p.grabPoints.reset();
        for(const auto& g:records)if(g.weapon==pack.weapon&&g.model==normalized(input.model)&&g.path==normalized(input.path)&&g.name==input.name)p.grabPoints=g.points;
    }
    return total;
}
}
