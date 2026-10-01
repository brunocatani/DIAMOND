#include "ContentCatalog.h"
#include "GrabLocations.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <bcrypt.h>

namespace diamond {
namespace {
using Json=nlohmann::json;
constexpr std::uintmax_t maxFileBytes=16*1024*1024,maxCatalogBytes=256*1024*1024;
void require(bool ok,const char* reason){if(!ok)throw std::runtime_error(reason);}
bool packId(std::string_view id) {
    return !id.empty()&&id.size()<=128&&id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-_")==std::string_view::npos&&id.find("..") == std::string_view::npos;
}
std::filesystem::path filePath(const std::filesystem::path& root,const std::string& name) {
    require(!name.empty()&&name.size()<512&&name.find('\0')==std::string::npos&&name.find_first_of(":\\") == std::string::npos,"Invalid pack-relative path");
    const std::filesystem::path relative(name);require(!relative.is_absolute()&&!relative.has_root_path(),"Absolute pack path");
    for(const auto& part:relative)require(part!=".."&&part!="."&&!part.empty(),"Pack path escapes its namespace");
    return root/relative;
}
std::string read(const std::filesystem::path& file,std::uintmax_t& budget) {
    const auto size=std::filesystem::file_size(file);
    require(size>0&&size<=maxFileBytes&&size<=budget,"Content file/catalog exceeds its startup budget");budget-=size;
    std::ifstream stream(file,std::ios::binary);std::string bytes(static_cast<std::size_t>(size),'\0');
    require(static_cast<bool>(stream.read(bytes.data(),static_cast<std::streamsize>(size))),"Incomplete content file read");return bytes;
}
std::string sha256(std::string_view bytes) {
    struct Algorithm {BCRYPT_ALG_HANDLE handle{};~Algorithm(){if(handle)BCryptCloseAlgorithmProvider(handle,0);}} algorithm;
    require(BCryptOpenAlgorithmProvider(&algorithm.handle,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0,"SHA-256 provider unavailable");
    std::array<unsigned char,32> result{};
    require(BCryptHash(algorithm.handle,nullptr,0,reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data())),static_cast<ULONG>(bytes.size()),result.data(),static_cast<ULONG>(result.size()))>=0,"Content digest failed");
    constexpr char hex[]="0123456789abcdef";std::string text; text.reserve(64);
    for(auto byte:result){text.push_back(hex[byte>>4]);text.push_back(hex[byte&15]);}return text;
}
Mechanism mechanism(std::string_view id) {
    if(id=="pistol.slide-detachable.v1")return Mechanism::Pistol;
    if(id=="rifle.ar15-detachable.v1")return Mechanism::ChargingHandle;
    if(id=="rifle.operating-handle-rocking.v1")return Mechanism::OperatingHandle;
    if(id=="rifle.reciprocating-detachable.v1")return Mechanism::ReciprocatingBolt;
    if(id=="sniper.manual-bolt-detachable.v1")return Mechanism::ManualBolt;
    throw std::runtime_error("Unsupported reload template/version");
}
std::vector<ContentWeapon> load(const std::filesystem::path& manifest,std::uintmax_t& budget) {
    const auto root=manifest.parent_path();const auto metadata=Json::parse(read(manifest,budget));
    require(metadata.at("format")=="diamond-native-content-pack"&&metadata.at("version")==1,"Unsupported native content manifest");
    const auto id=metadata.at("id").get<std::string>();require(packId(id)&&root.filename().string()==id,"Pack identity does not match its directory");
    const auto& files=metadata.at("files");require(files.is_object()&&!files.empty()&&files.size()<=128,"Invalid content file list");
    std::map<std::string,std::string> validated;
    for(const auto& [name,value]:files.items()) {
        const auto expected=value.get<std::string>();require(expected.size()==64&&expected.find_first_not_of("0123456789abcdef")==std::string::npos,"Invalid content digest");
        auto bytes=read(filePath(root,name),budget);require(sha256(bytes)==expected,"Content differs from its manifest; re-export the complete pack");validated.emplace(name,std::move(bytes));
    }
    const auto resolve=[&](const Json& field)->const std::string&{const auto found=validated.find(field.get<std::string>());require(found!=validated.end(),"Content reference has no validated digest");return found->second;};
    const auto& weapons=metadata.at("weapons");require(weapons.is_array()&&!weapons.empty()&&weapons.size()<=32,"Invalid weapon list");
    std::vector<ContentWeapon> result;
    for(const auto& item:weapons) {
        ContentWeapon entry;entry.packId=id;entry.templateId=item.at("template");const auto expected=mechanism(entry.templateId);
        entry.profile=parseSlidePack(resolve(item.at("profiles")));
        require(std::all_of(entry.profile.variants.begin(),entry.profile.variants.end(),[&](const auto& variant){return variant.profile.mechanism==expected;}),"Profile behavior differs from its declared template");
        const auto locations=parseGrabLocations(resolve(item.at("grabs")));std::vector<GrabLocations> applicable;
        for(const auto& location:locations)if(matchesGrabSource(entry.profile,location))applicable.push_back(location);
        applyGrabLocations(entry.profile,applicable);
        entry.magazines=parseMagazines(resolve(item.at("magazines")));validateMagazineCoverage(entry.profile,entry.magazines);
        if(item.contains("sounds")){entry.sounds=parseSounds(resolve(item.at("sounds")));validateSoundCoverage(entry.profile,entry.sounds);}
        result.push_back(std::move(entry));
    }
    return result;
}
}
ContentCatalog loadContentCatalog(const std::filesystem::path& directory) {
    ContentCatalog result;std::vector<std::filesystem::path> manifests;
    try {
        if(!std::filesystem::exists(directory))return result;
        for(const auto& entry:std::filesystem::directory_iterator(directory))if(entry.is_directory()&&std::filesystem::is_regular_file(entry.path()/"manifest.json")) {
            require(manifests.size()<256,"Too many installed content packs; maximum is 256");manifests.push_back(entry.path()/"manifest.json");
        }
        std::sort(manifests.begin(),manifests.end());
    }catch(const std::exception& error){result.issues.push_back({"catalog",error.what()});return result;}
    std::uintmax_t budget=maxCatalogBytes;std::size_t worldObjects=0;
    for(const auto& manifest:manifests) {
        try {
            const auto available=std::min(budget,std::uintmax_t{64*1024*1024});auto remaining=available;
            auto entries=load(manifest,remaining);std::size_t objects=0;for(const auto& entry:entries)objects+=entry.magazines.size()*2;
            require(worldObjects+objects<=512,"World magazine catalog capacity exceeded; pack was not activated");
            budget-=available-remaining;
            worldObjects+=objects;
            for(auto& entry:entries)result.weapons.push_back(std::move(entry));
        }catch(const std::exception& error){result.issues.push_back({manifest.parent_path().filename().string(),error.what()});}
    }
    return result;
}
}
