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
#include <sstream>
#include <stdexcept>

namespace diamond {
namespace {
using Json=nlohmann::json;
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
// Extended Windows paths do not normalize forward slashes. Pack manifests
// use portable '/' paths, including in deeply nested creator workspaces.
std::filesystem::path native(std::filesystem::path file){file.make_preferred();return file;}
bool fileExists(const std::filesystem::path& file){return std::filesystem::is_regular_file(native(file));}
std::string read(const std::filesystem::path& file) {
    const auto path=native(file);
    std::ifstream stream(path,std::ios::binary);
    if(!stream)throw std::runtime_error("Cannot open content file: "+path.string());
    std::ostringstream bytes;bytes<<stream.rdbuf();
    if(stream.bad()||bytes.bad())throw std::runtime_error("Incomplete content file read: "+path.string());
    return bytes.str();
}
Mechanism mechanism(std::string_view id) {
    if(id=="rifle.open-bolt-handle-detachable.v1")return Mechanism::ChargingHandle;
    if(id=="shotgun.break-action.v1")return Mechanism::BreakAction;
    if(id=="revolver.double-action-speedloader.v1")return Mechanism::Revolver;
    if(id=="energy.cell-lever.v1")return Mechanism::CellLever;
    if(id=="energy.manual-cell.v1")return Mechanism::ManualCell;
    if(id=="pistol.slide-detachable.v1")return Mechanism::Pistol;
    if(id=="rifle.hk-slap-detachable.v1"||id=="rifle.hk-slap-catch-detachable.v1"||id=="rifle.aug-locking-handle.v1")return Mechanism::ChargingHandle;
    if(id=="rifle.ar15-detachable.v1"||id=="rifle.ar15-stroke-detachable.v1"||id=="rifle.independent-handle-rocking.v1")return Mechanism::ChargingHandle;
    if(id=="rifle.operating-handle-rocking.v1")return Mechanism::OperatingHandle;
    if(id=="shotgun.self-loading-tube.v1"||id=="rifle.reciprocating-detachable.v1"||id=="rifle.reciprocating-manual-detachable.v1"||id=="rifle.reciprocating-rocking.v1"||
       id=="rifle.rotary-handle-detachable.v1"||id=="shotgun.self-loading-detachable.v1")return Mechanism::ReciprocatingBolt;
    if(id=="sniper.manual-bolt-detachable.v1"||id=="sniper.manual-bolt-fixed.v1"||id=="shotgun.pump-tube.v1"||id=="rifle.lever-tube.v1")return Mechanism::ManualBolt;
    throw std::runtime_error("Unsupported reload template/version");
}
MagazineRelease templateMagazineRelease(std::string_view id) {
    if(id=="shotgun.break-action.v1"||id=="shotgun.self-loading-tube.v1"||id=="sniper.manual-bolt-fixed.v1"||id=="shotgun.pump-tube.v1"||id=="rifle.lever-tube.v1")return MagazineRelease::None;
    if(id=="energy.cell-lever.v1"||id=="revolver.double-action-speedloader.v1")return MagazineRelease::Mechanism;
    if(id=="energy.manual-cell.v1"||id=="rifle.reciprocating-manual-detachable.v1"||id=="rifle.reciprocating-rocking.v1"||
       id=="rifle.operating-handle-rocking.v1"||id=="rifle.independent-handle-rocking.v1"||
       id=="rifle.rotary-handle-detachable.v1"||id=="shotgun.self-loading-detachable.v1"||
       id=="sniper.manual-bolt-detachable.v1"||id=="rifle.hk-slap-detachable.v1"||id=="rifle.hk-slap-catch-detachable.v1")return MagazineRelease::Manual;
    return MagazineRelease::Button;
}
FormKey formKey(const std::string& value) {
    const auto colon=value.find(':');require(colon>0&&colon<255&&value.size()-colon==7&&value.find_first_of("/\\")==std::string::npos,"Invalid object FormKey");
    FormKey result{value.substr(0,colon),0};for(auto& c:result.plugin)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const auto converted=std::from_chars(value.data()+colon+1,value.data()+value.size(),result.localId,16);
    require(converted.ec==std::errc{}&&converted.ptr==value.data()+value.size()&&result.localId,"Invalid object local ID");return result;
}
struct GeneratedObject {
    struct Identity {FormKey form;std::string model,name;} identity;
    bool active{};
};
struct GeneratedBindings {
    std::map<std::string,GeneratedObject> objects;
    std::string error,plugin,sourcePlugin;
};
GeneratedBindings generatedBindings(const std::filesystem::path& dataRoot,const std::string& path) {
    GeneratedBindings bindings;
    try {
        require(!dataRoot.empty(),"Generated content requires the effective game Data view");
        const auto metadata=Json::parse(read(filePath(dataRoot,path)));
        bindings.plugin=metadata.at("plugin").get<std::string>();
        const auto plugin=formKey(bindings.plugin+":000800").plugin;
        const bool grouped=metadata.at("version")==2;
        if(grouped)bindings.sourcePlugin=formKey(metadata.at("sourcePlugin").get<std::string>()+":000800").plugin;
        require(metadata.at("format")=="diamond-object-bindings"&&
            (grouped?(plugin.ends_with(".esp")||plugin.ends_with(".esl")):(metadata.at("version")==1&&plugin=="diamond_generated.esp")),"Unsupported generated object bindings");
        require(fileExists(filePath(dataRoot,bindings.plugin)),"Generated object plugin is missing");
        const auto& objects=metadata.at("objects");require(objects.is_object()&&objects.size()<=8192,"Invalid generated object count");
        std::set<std::uint32_t> ids;
        for(const auto& [id,value]:objects.items()) {
            require(id.size()<201&&id.find('/')!=std::string::npos,"Invalid logical object ID");
            GeneratedObject object;object.identity.form=formKey(value.at("form"));object.identity.model=value.at("model");object.identity.name=value.at("name");
            require(object.identity.form.plugin==plugin&&(!grouped||object.identity.form.localId<=0xfff)&&ids.insert(object.identity.form.localId).second,"Duplicate/foreign generated form");
            require(!object.identity.name.empty()&&object.identity.name.size()<=256,"Invalid generated object name");
            (void)filePath(dataRoot/"Meshes",object.identity.model);
            if(grouped){auto model=object.identity.model;for(auto& c:model)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));require(model.starts_with(plugin.substr(0,plugin.size()-4)+"/"),"Generated model is outside its ESL namespace");}
            object.active=value.at("active").get<bool>();
            bindings.objects.emplace(id,std::move(object));
        }
    }catch(const std::exception& error){bindings.objects.clear();bindings.error=error.what();}
    return bindings;
}
std::vector<ContentWeapon> load(const std::filesystem::path& manifest,std::map<std::string,GeneratedBindings>& bindingFiles,const std::filesystem::path& dataRoot,const Json& metadata,const std::set<std::pair<std::string,std::uint32_t>>& groupedWeapons) {
    const auto root=manifest.parent_path();
    require(metadata.at("format")=="diamond-content-pack"&&metadata.at("version")==1,"Unsupported content manifest");
    const auto id=metadata.at("id").get<std::string>();require(packId(id)&&root.filename().string()==id,"Pack identity does not match its directory");
    const auto bindingPath=metadata.value("objectBindings",std::string("F4SE/Plugins/DIAMOND/Generated/objects.json"));
    require(bindingPath.starts_with("F4SE/Plugins/DIAMOND/Generated/"),"Object bindings are outside the generated namespace");
    if(metadata.contains("generatedPlugin")&&!fileExists(filePath(dataRoot,metadata.at("generatedPlugin").get<std::string>())))return {};
    auto foundBindings=bindingFiles.find(bindingPath);
    if(foundBindings==bindingFiles.end())foundBindings=bindingFiles.emplace(bindingPath,generatedBindings(dataRoot,bindingPath)).first;
    const auto& bindings=foundBindings->second;
    require(bindings.error.empty(),bindings.error.c_str());
    require(!metadata.contains("generatedPlugin")||metadata.at("generatedPlugin")==bindings.plugin,"Pack and object plugin differ");
    // Each behavior document is read once, from its own pack's namespace.
    std::map<std::string,std::string> documents;
    const auto resolve=[&](const Json& field)->const std::string&{
        const auto name=field.get<std::string>();
        require(name.starts_with("F4SE/Plugins/DIAMOND/Packs/"+id+"/"),"Content file is outside its pack namespace");
        auto found=documents.find(name);
        if(found==documents.end()){require(documents.size()<128,"Invalid content file list");found=documents.emplace(name,read(filePath(dataRoot,name))).first;}
        return found->second;};
    const auto& weapons=metadata.at("weapons");require(weapons.is_array()&&!weapons.empty()&&weapons.size()<=content_limits::weaponsPerPack,"Invalid weapon list");
    std::vector<ContentWeapon> result;
    std::set<std::string> models;
    std::set<std::string> usedObjects;
    for(const auto& item:weapons) {
        const auto declared=formKey(item.at("record"));
        if(!metadata.contains("generatedPlugin")&&groupedWeapons.contains({declared.plugin,declared.localId}))continue;
        ContentWeapon entry;entry.packId=id;entry.generatedPlugin=bindings.plugin;entry.templateId=item.at("template");
        entry.profile=parseSlidePack(resolve(item.at("profiles")));
        for(auto& variant:entry.profile.variants) {
            auto& p=variant.profile;
            const auto& behavior=p.templateId.empty()?entry.templateId:p.templateId;
            require(p.mechanism==mechanism(behavior),"Profile behavior differs from its declared template");
            if(p.templateId.empty())p.magazineRelease=templateMagazineRelease(behavior);
            const bool slap=behavior=="rifle.hk-slap-detachable.v1"||behavior=="rifle.hk-slap-catch-detachable.v1"||behavior=="rifle.aug-locking-handle.v1";
            require(p.hkSlap==slap&&p.singleHandle==(behavior=="rifle.aug-locking-handle.v1"),"Locking-handle behavior differs from its declared template");
            if(!p.feed) {
                const bool tube=behavior=="shotgun.self-loading-tube.v1"||behavior=="shotgun.pump-tube.v1"||behavior=="rifle.lever-tube.v1";
                p.feed=Profile::Feed{tube||behavior=="sniper.manual-bolt-fixed.v1"||behavior=="shotgun.break-action.v1",tube,behavior=="rifle.lever-tube.v1"};
            }
            require(!p.feed->tubeFeed||p.feed->unitLoading,"Tube behavior requires individual loading");
            require(!p.feed->loadWhileClosed||p.feed->unitLoading,"Closed-action loading requires individual loading");
        }
        require(bindings.sourcePlugin.empty()||entry.profile.weapon.plugin==bindings.sourcePlugin,"Weapon belongs to another generated source group");
        const auto locations=parseGrabLocations(resolve(item.at("grabs")));std::vector<GrabLocations> applicable;
        for(const auto& location:locations)if(matchesGrabSource(entry.profile,location))applicable.push_back(location);
        applyGrabLocations(entry.profile,applicable);
        entry.magazines=parseMagazines(resolve(item.at("magazines")));
        // Hand fits and physical objects belong to magazines. Feed/cycle rules
        // belong to the selected assembly and are applied only when binding it.
        for(auto& magazine:entry.magazines) {
            const auto first=std::find_if(entry.profile.variants.begin(),entry.profile.variants.end(),[&](const auto& v){return v.magazine==magazine.record;});
            if(first==entry.profile.variants.end())continue;
            const auto feed=*first->profile.feed;
            const bool common=std::all_of(entry.profile.variants.begin(),entry.profile.variants.end(),[&](const auto& v){
                return v.magazine!=magazine.record||(v.profile.feed->unitLoading==feed.unitLoading&&v.profile.feed->tubeFeed==feed.tubeFeed&&v.profile.feed->loadWhileClosed==feed.loadWhileClosed);});
            if(common){magazine.unitLoading=feed.unitLoading;magazine.tubeFeed=feed.tubeFeed;magazine.loadWhileClosed=feed.loadWhileClosed;}
        }
        validateMagazineCoverage(entry.profile,entry.magazines);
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
                if(models.insert(object.identity.model).second)
                    require(fileExists(filePath(dataRoot/"Meshes",object.identity.model)),"Finished magazine model is missing");
                if(full){magazine->fullForm=object.identity.form;magazine->expectedFullModel=object.identity.model;}
                else {magazine->emptyForm=object.identity.form;magazine->expectedEmptyModel=object.identity.model;}
            }
        }
        if(item.contains("sounds")){entry.sounds=parseSounds(resolve(item.at("sounds")));validateSoundCoverage(entry.profile,entry.sounds);}
        result.push_back(std::move(entry));
    }
    return result;
}
}
ContentCatalog loadContentCatalog(const std::filesystem::path& directory,const std::filesystem::path& dataRoot,const std::function<bool(std::string_view)>& enabledPlugin) {
    ContentCatalog result;std::vector<std::filesystem::path> manifests;
    try {
        auto native=directory;native.make_preferred();
        if(!std::filesystem::exists(native))return result;
        for(const auto& entry:std::filesystem::directory_iterator(native))if(entry.is_directory()&&std::filesystem::is_regular_file(entry.path()/"manifest.json")) {
            require(manifests.size()<8192,"Too many installed content pack manifests; maximum is 8192");manifests.push_back(entry.path()/"manifest.json");
        }
        std::sort(manifests.begin(),manifests.end());
    }catch(const std::exception& error){result.issues.push_back({"catalog",error.what()});return result;}
    std::map<std::string,GeneratedBindings> bindings;
    std::size_t activePacks=0;
    std::vector<std::pair<std::filesystem::path,Json>> active;
    std::set<std::pair<std::string,std::uint32_t>> groupedWeapons;
    for(const auto& manifest:manifests) {
        try {
            auto metadata=Json::parse(read(manifest));
            const auto plugin=metadata.value("generatedPlugin",std::string("DIAMOND_Generated.esp"));
            if(enabledPlugin&&!enabledPlugin(plugin))continue;
            if(metadata.contains("generatedPlugin")) {
                if(!fileExists(filePath(dataRoot,plugin)))continue;
                for(const auto& weapon:metadata.at("weapons")) {
                    const auto key=formKey(weapon.at("record"));groupedWeapons.emplace(key.plugin,key.localId);
                }
            }
            active.emplace_back(manifest,std::move(metadata));
        }catch(const std::exception& error){result.issues.push_back({manifest.parent_path().filename().string(),error.what()});}
    }
    for(const auto& [manifest,metadata]:active) {
        try {
            auto entries=load(manifest,bindings,dataRoot,metadata,groupedWeapons);
            if(!entries.empty())require(++activePacks<=content_limits::packs,"Too many active reload packs");
            std::int64_t installed{};
            try{installed=std::filesystem::last_write_time(manifest).time_since_epoch().count();}catch(const std::exception&){}
            for(auto& entry:entries){entry.installed=installed;result.weapons.push_back(std::move(entry));}
        }catch(const std::exception& error){result.issues.push_back({manifest.parent_path().filename().string(),error.what()});}
    }
    return result;
}
}
