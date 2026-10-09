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
// fixtures. DIAMOND never reads finished models or the generated ESP's bytes,
// so placeholder bytes exercise the complete generated-catalog contract.
std::map<std::string,std::string> install(const fs::path& fixtures,const fs::path& data) {
    std::map<std::string,std::string> names;Json objects=Json::object(),ids=Json::array();std::uint32_t form=0x800;
    for(const std::string name:testbeds) {
        const auto metadata=readJson(fixtures/(name+"Pack.json"));const auto id=metadata.at("id").get<std::string>();names[id]=name;ids.push_back(id);
        Json files=Json::array(),weapon={{"record",readJson(fixtures/(name+".json")).at("weapon")},{"template",metadata.at("template")},{"magazineObjects",metadata.at("magazineObjects")}};
        for(const auto& [kind,suffix]:std::array<std::pair<const char*,const char*>,4>{{{"profiles",""},{"magazines","Magazines"},{"sounds","Sounds"},{"grabs","Grabs"}}}) {
            const auto path=packsPath+id+"/"+kind+".json";
            writeFile(data/path,readFile(fixtures/(name+suffix+".json")));files.push_back(path);weapon[kind]=path;
        }
        for(const auto& [object,objectName]:metadata.at("objects").items()) {
            const auto model="DIAMOND/Packs/"+object+".nif";
            writeFile(data/"Meshes"/model,"model "+object);files.push_back("Meshes/"+model);
            char key[32];std::snprintf(key,sizeof key,"DIAMOND_Generated.esp:%06x",form++);
            objects[object]={{"form",key},{"model",model},{"name",objectName},{"active",true}};
        }
        writeFile(data/(packsPath+id+"/manifest.json"),Json{{"format","diamond-content-pack"},{"version",1},{"id",id},{"files",files},{"weapons",Json::array({weapon})}}.dump());
    }
    writeFile(data/"DIAMOND_Generated.esp","placeholder generated plugin");
    writeFile(data/bindingsPath,Json{{"format","diamond-object-bindings"},{"version",1},{"plugin","DIAMOND_Generated.esp"},
        {"packs",ids},{"objects",objects}}.dump());
    return names;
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
    candidates.push_back(a);selection=diamond::selectContentVariant(candidates,state,parts);
    assert(selection.ambiguous&&selection.variant==0&&selection.index==1&&selection.ignored==2);
    {   // The newest installed claimant wins a shared configuration.
        struct Timed{diamond::ResolvedSlidePack forms;std::int64_t installed{};};
        std::vector<Timed> timed{{a.forms,5},{a.forms,9},{a.forms,7}};
        const auto newest=diamond::selectContentVariant(timed,state,parts);
        assert(newest.ambiguous&&newest.index==1&&newest.ignored==2);
    }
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
        assert(direct.weapon==entry.profile.weapon&&direct.variants.size()==entry.profile.variants.size());
        for(std::size_t i=0;i<direct.variants.size();++i) {
            const auto& x=direct.variants[i].profile;const auto& y=entry.profile.variants[i].profile;
            assert(x.grabPoints.has_value()==y.grabPoints.has_value()&&x.tracks.size()==y.tracks.size());
            if(x.grabPoints){assert(x.grabPoints->size()==y.grabPoints->size());for(std::size_t k=0;k<x.grabPoints->size();++k)assert((*x.grabPoints)[k].id==(*y.grabPoints)[k].id&&(*x.grabPoints)[k].position==(*y.grabPoints)[k].position);}
        }
        for(const auto& magazine:entry.magazines) {
            for(const auto& form:{magazine.fullForm,magazine.emptyForm})assert(form.plugin=="diamond_generated.esp"&&forms.insert(form.localId).second);
            assert(!magazine.expectedFullModel.empty()&&!magazine.expectedEmptyModel.empty()&&!magazine.expectedFullName.empty());
        }
        variants+=entry.profile.variants.size();magazines+=entry.magazines.size();
    }
    assert(variants==852&&magazines==135&&forms.size()==270);
    // Maker validates deep workspaces through extended "\\?\" paths, where
    // Windows does not normalize the manifests' '/' model and file paths.
    auto extended=fs::absolute(data);extended=fs::path(L"\\\\?\\"+extended.make_preferred().wstring());
    auto extendedPacks=extended/packsPath;extendedPacks.make_preferred();
    const auto viaExtended=diamond::loadContentCatalog(extendedPacks,extended);
    for(const auto& issue:viaExtended.issues)std::cerr<<"extended "<<issue.packId<<": "<<issue.message<<'\n';
    assert(viaExtended.issues.empty()&&viaExtended.weapons.size()==12);
    // Without the effective Data view, no pack can bind its world objects.
    assert(diamond::loadContentCatalog(packs,{}).weapons.empty());
    // Each manifest fails alone; the rest of the catalog stays active.
    writeFile(packs/"bad.pack/manifest.json",R"({"format":"invalid","version":99})");
    auto next=diamond::loadContentCatalog(packs,data);
    assert(next.weapons.size()==12&&next.issues.size()==1);
    // A pack reads only its own files.
    const auto badPack=[&](const std::string& profiles){
        writeFile(packs/"bad.pack/manifest.json",Json{{"format","diamond-content-pack"},{"version",1},{"id","bad.pack"},
            {"weapons",Json::array({{{"record","Glock19x.esp:000f9b"},{"template","pistol.slide-detachable.v1"},{"profiles",profiles}}})}}.dump());};
    badPack(packsPath+"testbed.glock/profiles.json");
    next=diamond::loadContentCatalog(packs,data);
    assert(next.weapons.size()==12&&issueFor(next,"bad.pack")=="Content file is outside its pack namespace");
    badPack(packsPath+"bad.pack/../testbed.glock/profiles.json");
    next=diamond::loadContentCatalog(packs,data);
    assert(next.weapons.size()==12&&issueFor(next,"bad.pack")=="Pack path escapes its namespace");
    auto manifest=readJson(packs/"testbed.m1a/manifest.json");manifest["weapons"][0]["template"]="future.unsupported.v1";
    writeFile(packs/"testbed.m1a/manifest.json",manifest.dump());
    next=diamond::loadContentCatalog(packs,data);
    assert(next.weapons.size()==11&&issueFor(next,"testbed.m1a")=="Unsupported reload template/version");
    // No hash verification (owner, 2026-10-05): a rewritten behavior
    // document, a replaced finished model and a rebuilt generated ESP keep
    // every pack active, and so do digest fields written by older exports.
    const auto glock=data/(packsPath+"testbed.glock/profiles.json");writeFile(glock,readJson(glock).dump(2));
    const auto bindings=readJson(data/bindingsPath);
    const auto model=std::find_if(bindings["objects"].begin(),bindings["objects"].end(),[](const auto& object){return object["model"].template get<std::string>().starts_with("DIAMOND/Packs/testbed.ru556/");});
    assert(model!=bindings["objects"].end());
    std::ofstream(data/"Meshes"/(*model)["model"].get<std::string>(),std::ios::binary|std::ios::app)<<'x';
    std::ofstream(data/"DIAMOND_Generated.esp",std::ios::binary|std::ios::app)<<'x';
    auto older=readJson(packs/"testbed.l118a2/manifest.json");older["files"]=Json{{packsPath+"testbed.l118a2/profiles.json",std::string(64,'0')}};
    older["weapons"][0]["sourceRequirements"]=Json::array();writeFile(packs/"testbed.l118a2/manifest.json",older.dump());
    auto stamped=bindings;stamped["pluginSha256"]=std::string(64,'0');
    for(auto& object:stamped["objects"])object["modelSha256"]=std::string(64,'0');
    writeFile(data/bindingsPath,stamped.dump());
    next=diamond::loadContentCatalog(packs,data);
    for(const auto& issue:next.issues)if(issue.packId!="bad.pack"&&issue.packId!="testbed.m1a")std::cerr<<issue.packId<<": "<<issue.message<<'\n';
    assert(next.weapons.size()==11);
    // A missing finished model deactivates only the pack that ships it.
    fs::remove(data/"Meshes"/(*model)["model"].get<std::string>());
    next=diamond::loadContentCatalog(packs,data);
    assert(next.weapons.size()==10&&issueFor(next,"testbed.ru556")=="Finished magazine model is missing");
    // Without the generated ESP no pack can bind its world objects.
    fs::remove(data/"DIAMOND_Generated.esp");
    next=diamond::loadContentCatalog(packs,data);
    assert(next.weapons.empty()&&issueFor(next,"testbed.timberwolf")=="Generated object plugin is missing");
    std::cout<<"PASS twelve generated packs, 852 variants, 135 magazines, 270 bound objects, moving grab preservation, isolated namespace/template/model rejection, and no digest checks on documents, models or the ESP\n";
}
