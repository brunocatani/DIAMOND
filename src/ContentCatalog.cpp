#include "ContentCatalog.h"
#include "ContentLimits.h"
#include "GrabLocations.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>

namespace diamond {
namespace {
using Json=nlohmann::json;
constexpr auto maxFileBytes=content_limits::fileBytes,maxCatalogBytes=content_limits::catalogBytes;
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
    // Extended Windows paths do not normalize forward slashes. Pack manifests
    // use portable '/' paths, including in deeply nested creator workspaces.
    auto native=file;native.make_preferred();
    const auto size=std::filesystem::file_size(native);
    require(size>0&&size<=maxFileBytes&&size<=budget,"Content file/catalog exceeds its startup budget");budget-=size;
    std::ifstream stream(native,std::ios::binary);std::string bytes(static_cast<std::size_t>(size),'\0');
    require(static_cast<bool>(stream.read(bytes.data(),static_cast<std::streamsize>(size))),"Incomplete content file read");return bytes;
}
Mechanism mechanism(std::string_view id) {
    if(id=="pistol.slide-detachable.v1")return Mechanism::Pistol;
    if(id=="rifle.ar15-detachable.v1")return Mechanism::ChargingHandle;
    if(id=="rifle.operating-handle-rocking.v1")return Mechanism::OperatingHandle;
    if(id=="rifle.reciprocating-detachable.v1")return Mechanism::ReciprocatingBolt;
    if(id=="sniper.manual-bolt-detachable.v1")return Mechanism::ManualBolt;
    throw std::runtime_error("Unsupported reload template/version");
}
FormKey formKey(const std::string& value) {
    const auto colon=value.find(':');require(colon>0&&colon<255&&value.size()-colon==7&&value.find_first_of("/\\")==std::string::npos,"Invalid object FormKey");
    FormKey result{value.substr(0,colon),0};for(auto& c:result.plugin)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const auto converted=std::from_chars(value.data()+colon+1,value.data()+value.size(),result.localId,16);
    require(converted.ec==std::errc{}&&converted.ptr==value.data()+value.size()&&result.localId,"Invalid object local ID");return result;
}
struct GeneratedObject {
    struct Identity {FormKey form;std::string model,name;} identity;
    std::string modelHash;
    bool active{};
};
struct GeneratedBindings {
    std::map<std::string,GeneratedObject> objects;
    std::map<std::string,std::string> packs;
    std::string error;
};
GeneratedBindings generatedBindings(const std::filesystem::path& dataRoot) {
    GeneratedBindings bindings;
    try {
        require(!dataRoot.empty(),"Generated content requires the effective game Data view");
        std::uintmax_t budget=32*1024*1024;
        const auto metadata=Json::parse(read(dataRoot/"F4SE/Plugins/DIAMOND/Generated/objects.json",budget));
        require(metadata.at("format")=="diamond-object-bindings"&&metadata.at("version")==1&&metadata.at("plugin")=="DIAMOND_Generated.esp","Unsupported generated object bindings");
        require(contentSha256(read(dataRoot/"DIAMOND_Generated.esp",budget))==metadata.at("pluginSha256").get<std::string>(),"Generated ESP and object bindings are from different builds");
        bindings.packs=metadata.at("packs").get<std::map<std::string,std::string>>();
        const auto& objects=metadata.at("objects");require(objects.is_object()&&objects.size()<=8192,"Invalid generated object count");
        std::set<std::uint32_t> ids;
        for(const auto& [id,value]:objects.items()) {
            require(id.size()<201&&id.find('/')!=std::string::npos,"Invalid logical object ID");
            GeneratedObject object;object.identity.form=formKey(value.at("form"));object.identity.model=value.at("model");object.identity.name=value.at("name");
            require(object.identity.form.plugin=="diamond_generated.esp"&&ids.insert(object.identity.form.localId).second,"Duplicate/foreign generated form");
            require(!object.identity.name.empty()&&object.identity.name.size()<=256,"Invalid generated object name");
            (void)filePath(dataRoot/"Meshes",object.identity.model);object.active=value.at("active").get<bool>();object.modelHash=value.at("modelSha256");
            require(object.modelHash.size()==64,"Missing finished model digest");
            bindings.objects.emplace(id,std::move(object));
        }
    }catch(const std::exception& error){bindings.objects.clear();bindings.packs.clear();bindings.error=error.what();}
    return bindings;
}
std::vector<ContentWeapon> load(const std::filesystem::path& manifest,std::uintmax_t& budget,const GeneratedBindings& bindings,const std::filesystem::path& dataRoot) {
    const auto root=manifest.parent_path();const auto manifestBytes=read(manifest,budget);const auto metadata=Json::parse(manifestBytes);
    const bool generated=metadata.at("format")=="diamond-content-pack";
    require((generated||metadata.at("format")=="diamond-native-content-pack")&&metadata.at("version")==1,"Unsupported content manifest");
    // Native-form packs remain offline preservation fixtures. A live Data view
    // uses only generated identities, without recognition of old saved objects.
    require(generated||dataRoot.empty(),"Development native-form content cannot run in a game Data catalog; install a finished generated pack");
    const auto id=metadata.at("id").get<std::string>();require(packId(id)&&root.filename().string()==id,"Pack identity does not match its directory");
    if(generated){require(bindings.error.empty(),bindings.error.c_str());const auto receipt=bindings.packs.find(id);require(receipt!=bindings.packs.end()&&receipt->second==contentSha256(manifestBytes),"Pack and generated object bindings are from different builds");}
    const auto& files=metadata.at("files");require(files.is_object()&&!files.empty()&&files.size()<=128,"Invalid content file list");
    std::map<std::string,std::string> validated;
    for(const auto& [name,value]:files.items()) {
        const auto expected=value.get<std::string>();require(expected.size()==64&&expected.find_first_not_of("0123456789abcdef")==std::string::npos,"Invalid content digest");
        if(generated)require(name.starts_with("F4SE/Plugins/DIAMOND/Packs/"+id+"/")||name.starts_with("Meshes/DIAMOND/Packs/"+id+"/"),"Content file is outside its pack namespace");
        auto bytes=read(filePath(generated?dataRoot:root,name),budget);require(contentSha256(bytes)==expected,"Content differs from its manifest; re-export the complete pack");validated.emplace(name,std::move(bytes));
    }
    const auto resolve=[&](const Json& field)->const std::string&{const auto found=validated.find(field.get<std::string>());require(found!=validated.end(),"Content reference has no validated digest");return found->second;};
    const auto& weapons=metadata.at("weapons");require(weapons.is_array()&&!weapons.empty()&&weapons.size()<=content_limits::weaponsPerPack,"Invalid weapon list");
    std::vector<ContentWeapon> result;
    std::map<std::string,std::string> modelHashes;
    std::set<std::string> usedObjects;
    for(const auto& item:weapons) {
        ContentWeapon entry;entry.packId=id;entry.templateId=item.at("template");const auto expected=mechanism(entry.templateId);
        entry.profile=parseSlidePack(resolve(item.at("profiles")));
        require(std::all_of(entry.profile.variants.begin(),entry.profile.variants.end(),[&](const auto& variant){return variant.profile.mechanism==expected;}),"Profile behavior differs from its declared template");
        const auto locations=parseGrabLocations(resolve(item.at("grabs")));std::vector<GrabLocations> applicable;
        for(const auto& location:locations)if(matchesGrabSource(entry.profile,location))applicable.push_back(location);
        applyGrabLocations(entry.profile,applicable);
        entry.magazines=parseMagazines(resolve(item.at("magazines")),generated);validateMagazineCoverage(entry.profile,entry.magazines);
        if(generated) {
            const auto& requirements=item.at("sourceRequirements");require(requirements.is_array()&&requirements.size()==entry.profile.variants.size(),"Missing configuration source requirements");
            entry.variantSources.resize(entry.profile.variants.size());
            for(const auto& requirement:requirements){const auto receiver=formKey(requirement.at("receiver")),magazine=formKey(requirement.at("magazine"));
                const auto operating=requirement.contains("operatingPart")?formKey(requirement.at("operatingPart")):FormKey{};
                const auto variant=std::find_if(entry.profile.variants.begin(),entry.profile.variants.end(),[&](const auto& v){return v.receiver==receiver&&v.magazine==magazine&&v.operatingPart==operating;});
                require(variant!=entry.profile.variants.end(),"Source requirements name an unknown configuration");
                auto& decoded=entry.variantSources[static_cast<std::size_t>(variant-entry.profile.variants.begin())];require(decoded.empty(),"Duplicate configuration source requirements");
                const auto& resources=requirement.at("resources");require(resources.is_array()&&!resources.empty()&&resources.size()<=512,"Invalid source resource budget");
                std::set<std::string> paths;for(const auto& source:resources){ContentSource value{source.at("path"),source.at("sha256")};
                    require(validContentSource(value)&&paths.insert(value.path).second,"Invalid or duplicate source fingerprint");decoded.push_back(std::move(value));}
                auto path=variant->profile.animation;std::replace(path.begin(),path.end(),'\\','/');
                std::transform(path.begin(),path.end(),path.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
                require(std::any_of(decoded.begin(),decoded.end(),[&](const auto& s){return s.path==path&&s.digest==variant->profile.animationHash;}),"Authored animation is absent from source requirements");}
            const auto& assignments=item.at("magazineObjects");require(assignments.is_array()&&assignments.size()==entry.magazines.size(),"Incomplete logical magazine assignments");
            std::set<std::pair<std::string,std::uint32_t>> assigned;
            for(const auto& assignment:assignments) {
                const auto source=formKey(assignment.at("record"));
                require(assigned.emplace(source.plugin,source.localId).second,"Duplicate logical magazine assignment");
                const auto magazine=std::find_if(entry.magazines.begin(),entry.magazines.end(),[&](const auto& value){return value.record==source;});
                require(magazine!=entry.magazines.end(),"Object assignment has no authored magazine");
                for(const auto full:{true,false}) {
                    const auto key=assignment.at(full?"full":"empty").get<std::string>();require(key.starts_with(id+"/"),"Logical object belongs to another pack");
                    require(usedObjects.insert(key).second,"Different authored fits cannot share one world object identity");
                    const auto found=bindings.objects.find(key);require(found!=bindings.objects.end()&&found->second.active,"Logical magazine object is not active in the generated ESP");
                    const auto& object=found->second;
                    if(!modelHashes.contains(object.identity.model))modelHashes[object.identity.model]=contentSha256(read(filePath(dataRoot/"Meshes",object.identity.model),budget));
                    require(modelHashes[object.identity.model]==object.modelHash,"Finished magazine model differs from its binding");
                    if(full){magazine->fullForm=object.identity.form;magazine->expectedFullModel=object.identity.model;magazine->expectedFullName=object.identity.name;}
                    else {magazine->emptyForm=object.identity.form;magazine->expectedEmptyModel=object.identity.model;magazine->expectedEmptyName=object.identity.name;}
                }
            }
        }
        if(item.contains("sounds")){entry.sounds=parseSounds(resolve(item.at("sounds")));validateSoundCoverage(entry.profile,entry.sounds);}
        result.push_back(std::move(entry));
    }
    return result;
}
}
ContentCatalog loadContentCatalog(const std::filesystem::path& directory,const std::filesystem::path& dataRoot) {
    ContentCatalog result;std::vector<std::filesystem::path> manifests;
    try {
        auto native=directory;native.make_preferred();
        if(!std::filesystem::exists(native))return result;
        for(const auto& entry:std::filesystem::directory_iterator(native))if(entry.is_directory()&&std::filesystem::is_regular_file(entry.path()/"manifest.json")) {
            require(manifests.size()<content_limits::packs,"Too many installed content packs; maximum is 256");manifests.push_back(entry.path()/"manifest.json");
        }
        std::sort(manifests.begin(),manifests.end());
    }catch(const std::exception& error){result.issues.push_back({"catalog",error.what()});return result;}
    const auto bindings=generatedBindings(dataRoot);
    std::uintmax_t budget=maxCatalogBytes;std::size_t worldObjects=0;
    for(const auto& manifest:manifests) {
        try {
            const auto available=std::min(budget,content_limits::packBytes);auto remaining=available;
            auto entries=load(manifest,remaining,bindings,dataRoot);std::size_t objects=0;for(const auto& entry:entries)objects+=entry.magazines.size()*2;
            require(worldObjects+objects<=content_limits::worldObjects,"World magazine catalog capacity exceeded; pack was not activated");
            budget-=available-remaining;
            worldObjects+=objects;
            for(auto& entry:entries)result.weapons.push_back(std::move(entry));
        }catch(const std::exception& error){result.issues.push_back({manifest.parent_path().filename().string(),error.what()});}
    }
    return result;
}
}
