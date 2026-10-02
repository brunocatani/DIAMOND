#include "ContentCatalog.h"
#include "GrabLocations.h"
#include "ContentSelection.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>

namespace {
namespace fs=std::filesystem;
using Json=nlohmann::json;
constexpr std::array testbeds{"Glock","L118A2","M1A","MK18","MK18Empire","RU556","SREPAR10","SREPHoneyBadger","SREPService","SREPXM16E1","Thanatos","Timberwolf"};
const std::string packsPath="F4SE/Plugins/DIAMOND/Packs/",bindingsPath="F4SE/Plugins/DIAMOND/Generated/objects.json";
std::string readFile(const fs::path& path){std::ifstream stream(path,std::ios::binary);assert(stream);std::ostringstream bytes;bytes<<stream.rdbuf();return bytes.str();}
void writeFile(const fs::path& path,const std::string& bytes){fs::create_directories(path.parent_path());std::ofstream(path,std::ios::binary)<<bytes;}
Json readJson(const fs::path& path){return Json::parse(readFile(path));}
// Assembles the Data view Maker's builder installs, from the frozen testbed
// fixtures. DIAMOND verifies ESP and model digests, never their contents, so
// placeholder bytes exercise the complete generated-catalog contract.
std::map<std::string,std::string> install(const fs::path& fixtures,const fs::path& data) {
    std::map<std::string,std::string> names;Json packs=Json::object(),objects=Json::object();std::uint32_t form=0x800;
    for(const std::string name:testbeds) {
        const auto metadata=readJson(fixtures/(name+"Pack.json"));const auto id=metadata.at("id").get<std::string>();names[id]=name;
        Json files=Json::object(),weapon={{"template",metadata.at("template")},{"sourceRequirements",metadata.at("sourceRequirements")},{"magazineObjects",metadata.at("magazineObjects")}};
        for(const auto& [kind,suffix]:std::array<std::pair<const char*,const char*>,4>{{{"profiles",""},{"magazines","Magazines"},{"sounds","Sounds"},{"grabs","Grabs"}}}) {
            const auto path=packsPath+id+"/"+kind+".json";const auto bytes=readFile(fixtures/(name+suffix+".json"));
            writeFile(data/path,bytes);files[path]=diamond::contentSha256(bytes);weapon[kind]=path;
        }
        for(const auto& [object,objectName]:metadata.at("objects").items()) {
            const auto model="DIAMOND/Packs/"+object+".nif",bytes="model "+object;
            writeFile(data/"Meshes"/model,bytes);files["Meshes/"+model]=diamond::contentSha256(bytes);
            char key[32];std::snprintf(key,sizeof key,"DIAMOND_Generated.esp:%06x",form++);
            objects[object]={{"form",key},{"model",model},{"modelSha256",diamond::contentSha256(bytes)},{"name",objectName},{"active",true}};
        }
        const auto manifest=Json{{"format","diamond-content-pack"},{"version",1},{"id",id},{"files",files},{"weapons",Json::array({weapon})}}.dump();
        writeFile(data/(packsPath+id+"/manifest.json"),manifest);packs[id]=diamond::contentSha256(manifest);
    }
    const std::string plugin="placeholder generated plugin";writeFile(data/"DIAMOND_Generated.esp",plugin);
    writeFile(data/bindingsPath,Json{{"format","diamond-object-bindings"},{"version",1},{"plugin","DIAMOND_Generated.esp"},
        {"pluginSha256",diamond::contentSha256(plugin)},{"packs",packs},{"objects",objects}}.dump());
    return names;
}
// Rewrites a manifest and records its digest in the bindings, as a rebuild would.
void rebind(const fs::path& data,const std::string& id,const Json& manifest) {
    const auto bytes=manifest.dump();writeFile(data/(packsPath+id+"/manifest.json"),bytes);
    auto bindings=readJson(data/bindingsPath);bindings["packs"][id]=diamond::contentSha256(bytes);writeFile(data/bindingsPath,bindings.dump());
}
std::string issueFor(const diamond::ContentCatalog& catalog,std::string_view pack) {
    const auto found=std::find_if(catalog.issues.begin(),catalog.issues.end(),[&](const auto& issue){return issue.packId==pack;});
    return found==catalog.issues.end()?std::string{}:found->message;
}
}
int main(int argc,char** argv) {
    if(argc==4&&std::string_view(argv[1])=="--published") {
        const fs::path data(argv[2]),source(argv[3]);
        const auto catalog=diamond::loadContentCatalog(data/packsPath,data);
        for(const auto& issue:catalog.issues)std::cerr<<issue.packId<<": "<<issue.message<<'\n';
        assert(catalog.issues.empty()&&catalog.weapons.size()==12);
        std::size_t variants=0,magazines=0;std::set<std::uint32_t> objects;
        for(const auto& entry:catalog.weapons) {
            const auto original=diamond::loadSlidePack(source/(entry.packId.substr(8)+".json"));
            const auto grips=diamond::loadMagazines(source/(entry.packId.substr(8)+"Magazines.json"));
            assert(original.weapon==entry.profile.weapon&&original.variants.size()==entry.profile.variants.size());
            assert(entry.variantSources.size()==entry.profile.variants.size());
            for(const auto& requirements:entry.variantSources)assert(!requirements.empty());
            assert(grips.size()==entry.magazines.size());
            for(std::size_t i=0;i<grips.size();++i) {
                const auto& a=grips[i];const auto& b=entry.magazines[i];
                assert(a.record==b.record&&a.capacity==b.capacity&&a.parts.size()==b.parts.size());
                assert(a.emptyHidePrefix==b.emptyHidePrefix&&a.emptyHideNodes==b.emptyHideNodes&&a.parkedMagazinePath==b.parkedMagazinePath);
                assert(a.rightGrip.hand==b.rightGrip.hand);
                const auto same=[](const auto& x,const auto& y){
                    for(int k=0;k<9;++k)assert(x.rotate[k]==y.rotate[k]);
                    for(int k=0;k<3;++k)assert(x.translate[k]==y.translate[k]);
                    assert(x.scale==y.scale);
                };
                same(a.handInMagazine,b.handInMagazine);same(a.rightGrip.placement,b.rightGrip.placement);
                for(std::size_t k=0;k<a.fingers.size();++k){same(a.fingers[k],b.fingers[k]);same(a.rightGrip.fingers[k],b.rightGrip.fingers[k]);}
                for(const float u:{0.f,.25f,.5f,.75f,1.f})same(diamond::magazineRailPose(a,a.travel*u),diamond::magazineRailPose(b,b.travel*u));
                for(const auto& form:{b.fullForm,b.emptyForm})assert(form.plugin=="diamond_generated.esp"&&objects.insert(form.localId).second);
                assert(!b.expectedFullModel.empty()&&!b.expectedEmptyModel.empty());
            }
            variants+=entry.profile.variants.size();magazines+=entry.magazines.size();
        }
        assert(variants==852&&magazines==135&&objects.size()==270);
        std::cout<<"PASS twelve published packs, 852 configurations, 135 fits, both hands, curved magazine paths and 270 unique generated objects\n";return 0;
    }
    assert(argc==3);
    struct Entry{diamond::ResolvedSlidePack forms;};
    Entry a{{100,200,300,{{300,400,0}}}},b=a;b.forms.variants[0].magazine=401;
    std::vector<Entry> candidates{a,b};
    rock::api::weapon::WeaponCompositionStateV1 state;state.weaponFormId=100;state.weaponGenerationKey=1;state.entryCount=1;
    std::array<rock::api::weapon::WeaponCompositionEntryV1,1> parts{};parts[0].omodFormId=400;parts[0].flags=1;
    auto selection=diamond::selectContentVariant(candidates,state,parts);assert(selection.variant==0&&selection.index==0&&!selection.ambiguous);
    std::swap(candidates[0],candidates[1]);selection=diamond::selectContentVariant(candidates,state,parts);assert(selection.variant==0&&selection.index==1&&!selection.ambiguous);
    candidates.push_back(a);assert(diamond::selectContentVariant(candidates,state,parts).ambiguous);
    parts[0].omodFormId=401;selection=diamond::selectContentVariant(candidates,state,parts);assert(!selection.ambiguous&&selection.index==0);
    parts[0].omodFormId=402;assert(diamond::selectContentVariant(candidates,state,parts).variant<0);
    const fs::path fixtures(argv[1]);
    const auto data=fs::path(argv[2])/std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto names=install(fixtures,data);const auto packs=data/packsPath;
    const auto catalog=diamond::loadContentCatalog(packs,data);
    for(const auto& issue:catalog.issues)std::cerr<<issue.packId<<": "<<issue.message<<'\n';
    assert(catalog.issues.empty()&&catalog.weapons.size()==12);
    std::size_t variants=0,magazines=0;std::set<std::uint32_t> forms;
    for(const auto& entry:catalog.weapons) {
        const auto& name=names.at(entry.packId);
        auto direct=diamond::loadSlidePack(fixtures/(name+".json"));std::vector<diamond::GrabLocations> points;
        for(const auto& point:diamond::loadGrabLocations(fixtures/(name+"Grabs.json")))if(diamond::matchesGrabSource(direct,point))points.push_back(point);
        diamond::applyGrabLocations(direct,points);
        assert(direct.weapon==entry.profile.weapon&&direct.variants.size()==entry.profile.variants.size()&&entry.variantSources.size()==direct.variants.size());
        for(std::size_t i=0;i<direct.variants.size();++i) {
            const auto& x=direct.variants[i].profile;const auto& y=entry.profile.variants[i].profile;
            assert(x.grabPoints.has_value()==y.grabPoints.has_value()&&x.tracks.size()==y.tracks.size()&&!entry.variantSources[i].empty());
            if(x.grabPoints){assert(x.grabPoints->size()==y.grabPoints->size());for(std::size_t k=0;k<x.grabPoints->size();++k)assert((*x.grabPoints)[k].id==(*y.grabPoints)[k].id&&(*x.grabPoints)[k].position==(*y.grabPoints)[k].position);}
        }
        for(const auto& magazine:entry.magazines) {
            for(const auto& form:{magazine.fullForm,magazine.emptyForm})assert(form.plugin=="diamond_generated.esp"&&forms.insert(form.localId).second);
            assert(!magazine.expectedFullModel.empty()&&!magazine.expectedEmptyModel.empty()&&!magazine.expectedFullName.empty());
        }
        variants+=entry.profile.variants.size();magazines+=entry.magazines.size();
    }
    assert(variants==852&&magazines==135&&forms.size()==270);
    // Without the effective Data view, no pack can bind its world objects.
    assert(diamond::loadContentCatalog(packs,{}).weapons.empty());
    // Each manifest fails alone; the rest of the catalog stays active.
    writeFile(packs/"bad.pack/manifest.json",R"({"format":"invalid","version":99})");
    auto next=diamond::loadContentCatalog(packs,data);
    assert(next.weapons.size()==12&&next.issues.size()==1);
    const auto stolen=packsPath+"testbed.glock/profiles.json";const auto stolenDigest=diamond::contentSha256(readFile(data/stolen));
    rebind(data,"bad.pack",{{"format","diamond-content-pack"},{"version",1},{"id","bad.pack"},{"files",{{stolen,stolenDigest}}},{"weapons",Json::array()}});
    next=diamond::loadContentCatalog(packs,data);
    assert(next.weapons.size()==12&&issueFor(next,"bad.pack")=="Content file is outside its pack namespace");
    rebind(data,"bad.pack",{{"format","diamond-content-pack"},{"version",1},{"id","bad.pack"},{"files",{{packsPath+"bad.pack/../testbed.glock/profiles.json",stolenDigest}}},{"weapons",Json::array()}});
    next=diamond::loadContentCatalog(packs,data);
    assert(next.weapons.size()==12&&issueFor(next,"bad.pack")=="Pack path escapes its namespace");
    writeFile(data/stolen,"{}");
    next=diamond::loadContentCatalog(packs,data);
    assert(next.weapons.size()==11&&issueFor(next,"testbed.glock")=="Content differs from its manifest; re-export the complete pack");
    auto manifest=readJson(packs/"testbed.m1a/manifest.json");manifest["weapons"][0]["template"]="future.unsupported.v1";
    writeFile(packs/"testbed.m1a/manifest.json",manifest.dump());
    next=diamond::loadContentCatalog(packs,data);
    assert(next.weapons.size()==10&&issueFor(next,"testbed.m1a")=="Pack and generated object bindings are from different builds");
    rebind(data,"testbed.m1a",manifest);
    next=diamond::loadContentCatalog(packs,data);
    assert(next.weapons.size()==10&&issueFor(next,"testbed.m1a")=="Unsupported reload template/version");
    // A replaced finished model deactivates only the pack that ships it.
    const auto bindings=readJson(data/bindingsPath);
    const auto model=std::find_if(bindings["objects"].begin(),bindings["objects"].end(),[](const auto& object){return object["model"].template get<std::string>().starts_with("DIAMOND/Packs/testbed.ru556/");});
    assert(model!=bindings["objects"].end());
    std::ofstream(data/"Meshes"/(*model)["model"].get<std::string>(),std::ios::binary|std::ios::app)<<'x';
    next=diamond::loadContentCatalog(packs,data);
    assert(next.weapons.size()==9&&issueFor(next,"testbed.ru556")=="Content differs from its manifest; re-export the complete pack");
    // A stale generated ESP invalidates every installed pack.
    std::ofstream(data/"DIAMOND_Generated.esp",std::ios::binary|std::ios::app)<<'x';
    next=diamond::loadContentCatalog(packs,data);
    assert(next.weapons.empty()&&issueFor(next,"testbed.timberwolf")=="Generated ESP and object bindings are from different builds");
    std::cout<<"PASS twelve generated packs, 852 variants, 135 magazines, 270 bound objects, moving grab preservation, isolated digest/namespace/template/model rejection and stale ESP rejection\n";
}
