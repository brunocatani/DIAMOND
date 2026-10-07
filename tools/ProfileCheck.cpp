#include "Profile.h"
#include "Magazine.h"
#include "ReloadSounds.h"
#include "GrabLocations.h"
#include "ContentCatalog.h"
#include "ContentLimits.h"
#include <nlohmann/json.hpp>
#include <iostream>
#include <set>
int main(int argc,char** argv) {
    if(argc==2&&std::string_view(argv[1])=="--capabilities") {
        using namespace diamond::content_limits;
        std::cout<<nlohmann::json{{"format","diamond-content-validator"},{"version",1},{"catalog",true},{"sourcePluginESL",true},{"sourcePluginLightESP",true},
            {"limits",{{"packs",packs},{"worldObjects",worldObjects},{"weaponsPerPack",weaponsPerPack},
                {"variantsPerWeapon",variantsPerWeapon},{"fileBytes",fileBytes},{"packBytes",packBytes},{"catalogBytes",catalogBytes}}}}.dump()<<'\n';return 0;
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
