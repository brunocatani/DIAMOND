#include "Profile.h"
#include "Magazine.h"
#include "ReloadSounds.h"
#include "GrabLocations.h"
#include "ContentCatalog.h"
#include "ContentLimits.h"
#include "Admission.h"
#include <nlohmann/json.hpp>
#include <iostream>
#include <set>
#include <fstream>
#include <cstring>
#include <algorithm>
int main(int argc,char** argv) {
    if(argc==3&&std::string_view(argv[1])=="--source-bindings") {
        try {
            const auto scene=nlohmann::json::parse(std::ifstream(argv[2]));
            std::vector<rock::api::weaponparts::SourceV1> sources;
            nlohmann::json truncated=nlohmann::json::array();
            for(const auto& row:scene.at("sources")) {
                rock::api::weaponparts::SourceV1 source{};source.sourceKey=row.at("key");source.parentKey=row.at("parent");source.weaponGenerationKey=1;
                const auto name=row.at("name").get<std::string>();
                const auto count=std::min(name.size(),sizeof(source.name)-1);
                if(count!=name.size())truncated.push_back(name);
                std::memcpy(source.name,name.data(),count);source.name[count]='\0';sources.push_back(source);
            }
            nlohmann::json rows=nlohmann::json::array();bool valid=true;
            for(const auto& request:scene.at("requests")) {
                const auto path=request.at("path").get<std::string>();diamond::SourceMatch diagnostic;
                const auto key=diamond::resolveSource(path,scene.at("weaponForm"),1,sources,nullptr,&diagnostic);
                valid&=key!=0;rows.push_back({{"path",path},{"sourceKey",key},{"reason",diamond::sourceMatchReasonName(diagnostic.reason)},{"matches",diagnostic.matches}});
            }
            std::cout<<nlohmann::json{{"ok",valid},{"scope","editor-source-paths-only"},{"gameVerified",false},{"rows",rows},{"namesOutsideProviderWidth",truncated}}.dump()<<'\n';return valid?0:1;
        } catch(const std::exception& error) {std::cout<<nlohmann::json{{"ok",false},{"error",error.what()}}.dump()<<'\n';return 1;}
    }
    if(argc==2&&std::string_view(argv[1])=="--capabilities") {
        using namespace diamond::content_limits;
        std::cout<<nlohmann::json{{"format","diamond-content-validator"},{"version",1},{"catalog",true},{"sourcePluginESL",true},{"sourcePluginLightESP",true},
            {"sharedProfileCurves",true},{"limits",{{"packs",packs},{"weaponsPerPack",weaponsPerPack}}}}.dump()<<'\n';return 0;
    }
    if((argc==3&&std::string_view(argv[1])=="--catalog")||(argc>=4&&std::string_view(argv[1])=="--catalog-enabled")) {
        const std::filesystem::path data(argv[2]);
        std::set<std::string> plugins;for(int i=3;i<argc;++i){std::string name=argv[i];for(auto& c:name)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));plugins.insert(std::move(name));}
        const std::function<bool(std::string_view)> enabled=argc>=4?std::function<bool(std::string_view)>([&](std::string_view value){std::string name(value);for(auto& c:name)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));return plugins.contains(name);}):std::function<bool(std::string_view)>{};
        const auto catalog=diamond::loadContentCatalog(data/"F4SE/Plugins/DIAMOND/Packs",data,enabled);
        nlohmann::json issues=nlohmann::json::array();std::size_t objects=0,variants=0;
        for(const auto& issue:catalog.issues)issues.push_back({{"pack",issue.packId},{"reason",issue.message}});
        for(const auto& weapon:catalog.weapons){objects+=weapon.magazines.size()*2;variants+=weapon.profile.variants.size();}
        const bool valid=issues.empty()&&!catalog.weapons.empty();
        std::cout<<nlohmann::json{{"ok",valid},{"weapons",catalog.weapons.size()},{"variants",variants},{"objects",objects},{"issues",issues}}.dump()<<'\n';return valid?0:1;
    }
    if(argc!=6||std::string_view(argv[1])!="--authored"){std::cerr<<"Usage: DiamondProfileCheck --capabilities | --catalog <Data> | --authored <profiles> <magazines> <sounds> <grabs>\n";return 2;}
    try {
        auto pack=diamond::loadSlidePack(argv[2]);
        const auto magazines=diamond::loadMagazines(argv[3]);diamond::validateMagazineCoverage(pack,magazines);
        const auto sounds=diamond::loadSounds(argv[4]);diamond::validateSoundCoverage(pack,sounds);
        const auto grabs=diamond::loadGrabLocations(argv[5]);
        for(const auto& point:grabs)if(!diamond::matchesGrabSource(pack,point))throw std::runtime_error("Grab point belongs to another operating source");
        diamond::applyGrabLocations(pack,grabs);
        std::cout<<"Validated "<<pack.variants.size()<<" configurations and "<<magazines.size()<<" magazine fits through DIAMOND's runtime parsers\n";return 0;
    }catch(const std::exception& error){std::cerr<<"Rejected profile: "<<error.what()<<"\n";return 1;}
}
